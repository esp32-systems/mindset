// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      trap.c
//      Purpose :   The IBM trap : the I/O ports 0000-7FFF, caught for the BIOS to emulate
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The Mindset isn't an IBM PC underneath : nothing answers on the PC's ports (the
//      CGA's 3D4-3DA, the 8253 at 40-43, the 8255 at 60-63 ...). Instead every IN or OUT to
//      0000-7FFF is caught by the trap, and the BIOS does what the PC's device would have.
//
//      What the hardware does with an access (as MAME, and as the BIOS reads it) :
//
//          a write     two words go into the trap's buffer : the port, then the data (the
//                      bus's 16 bits : a byte to an odd port is in the high half)
//          a read      the port with bit 15 set (and a word of 0 after it, as MAME). The
//                      IN itself reads nothing useful : FF here.
//
//      The buffer asks for DMA channel 1 (DRQ1, shared with the FDC), which the BIOS points
//      at 8040 : a word read from 8040 is the next one in the buffer (0 if it is empty).
//      When the last has been taken the trap interrupts : its latch (cleared by reading
//      8048) is on INT0, shared with the FDC *(MAME)*, and NMI is pulsed.
//
//      That the trap raises NMI is worked out from the software, not from the hardware
//      (MAME has INT0 only) : the BIOS's vector 2 is the trap handler (F800:6558 : it clears
//      DHLT, reads 8048, and works through the buffer), while INT0's (F800:0E64) is the
//      FDC's, which asks the supervisory 8042 whether the FDC interrupted, and then works
//      through the trap's buffer too. An NMI can't be held off by CLI, so a trapped IN
//      always has the BIOS's value put into AX before the program sees it : the handler
//      puts it into the AX the program gets back (F800:6598).
//
//      The BIOS's handler (F800:6574) : the buffer is at BBE8:3ED4, up to four entries.
//      A word with bit 15 set is a read (the port in bits 0-14 : the read handlers'
//      table is at F800:647C) and ends the list ; any other non zero word is a write's
//      port, and the next word its data (the write handlers' table is at F800:64DC ; for
//      an odd port the data's bytes are swapped first). After that it sets DMA channel
//      1 up again (F800:65BE : 8 words from 8040 to BBE8:3ED4, source synchronised, TC)
//      and writes 8044 (what that does isn't known : it is left alone here, as is 804C,
//      which INT 13h reads before using the disk).
//
//      An access comes in as a byte or a word : a word to an even port is one access ; a
//      word to an odd port is two (the 80186 splits it), each a byte.
//
// *******************************************************************************************
// *******************************************************************************************

#include "mindset_module_local.h"

#define TRAP_WORDS      (8)                                                         // The buffer : the BIOS's DMA takes 8.

static uint16_t buffer[TRAP_WORDS];                                                 // What is waiting for the DMA,
static int count;                                                                   // how many,
static int position;                                                                // and the next one it takes.
static bool latch;                                                                  // The interrupt (INT0), till 8048 is read.
static uint32_t trapped;                                                            // Accesses caught, for the log.

// *******************************************************************************************
//
//                                      The buffer
//
// *******************************************************************************************

/**
 * @brief      Add a word to the buffer (lost, and logged, if it is full : the DMA isn't
 *             taking them).
 */
static void _TRPAdd(uint16_t word) {
    if (count >= TRAP_WORDS) {
        static int lost = 0;
        if (lost++ < 8) LOG("Trap : buffer full, %04X lost (at %04X:%04X)",word,cpu86.seg[CPU86_CS],cpu86.ip);
        return;
    }
    buffer[count++] = word;
}

/**
 * @brief      An access is in the buffer (logged, the first few) : ask the DMA for it. (If channel 1 isn't ready,
 *             DRQ1 stays up, and the 80186 serves it when the channel is started.)
 */
static void _TRPRequest(bool write,uint16_t port,uint16_t data) {
    if (trapped++ < 16) {                                                           // The first few, logged.
        LOG("Trap : %s %04X %04X at %04X:%04X",write ? "write" : "read ",port,data,cpu86.seg[CPU86_CS],cpu86.ip);
    }
    MCHSetDRQ1(DRQ1_TRAP,true);
}

// *******************************************************************************************
//
//                                  The trapped ports
//
// *******************************************************************************************

/**
 * @brief      A write to 0000-7FFF.
 *
 * @param[in]  port  The port
 * @param[in]  data  What is on the bus : the low half for an even port, the high for an
 *                   odd one (a byte is put on both here), or a word to an even port.
 */
void TRPWrite(uint16_t port,uint16_t data) {
    _TRPAdd(port & 0x7FFF);
    _TRPAdd(data);
    _TRPRequest(true,port,data);
}

/**
 * @brief      A read of 0000-7FFF.
 *
 * @param[in]  port  The port
 *
 * @return     What the IN reads : nothing drives the bus, so FF (the BIOS puts the real
 *             value in, through the NMI).
 */
uint16_t TRPRead(uint16_t port) {
    _TRPAdd((port & 0x7FFF) | 0x8000);
    _TRPAdd(0);
    _TRPRequest(false,port,0);
    return 0xFFFF;
}

// *******************************************************************************************
//
//                                      8040 and 8048
//
// *******************************************************************************************

/**
 * @brief      8040 (the DMA's) and 8048 (clear the interrupt), as words.
 *
 * @param[in]  port  8040 or 8048
 *
 * @return     8040 : the buffer's next word (0 if it is empty) ; 8048 : 0.
 */
uint16_t TRPPortRead(uint16_t port) {
    if (port == 0x8048) {                                                           // Clear the interrupt.
        latch = false;
        MCHSetINT0(INT0_TRAP,false);
        return 0x0000;
    }
    uint16_t word = (position < count) ? buffer[position++] : 0;                    // 8040 : the next word.
    if (position >= count && count != 0) {                                          // The last : DRQ1 down, interrupt.
        position = count = 0;
        MCHSetDRQ1(DRQ1_TRAP,false);
        latch = true;
        MCHSetINT0(INT0_TRAP,true);
        CPU86NMI();
    }
    return word;
}

/**
 * @brief      Writes to 8040 and 8048 do nothing.
 */
void TRPPortWrite(uint16_t port,uint16_t data) {
    (void)port;(void)data;
}

/**
 * @brief      As the machine resets : nothing waiting, no interrupt.
 */
void TRPReset(void) {
    count = position = 0;
    latch = false;
    trapped = 0;
    MCHSetDRQ1(DRQ1_TRAP,false);
    MCHSetINT0(INT0_TRAP,false);
}
