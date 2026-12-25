// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      cpu80186_peripherals.c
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
//      The PCB's registers (offsets from its base) :
//
//          22  EOI (end of interrupt)              A0-A8   Chip selects : UMCS LMCS PACS
//          24  Poll                                        MMCS MPCS
//          26  Poll status                         C0-CA   DMA channel 0 : source low, high,
//          28  Mask                                        destination low, high, count,
//          2A  Priority mask                               control
//          2C  In service                          D0-DA   DMA channel 1, the same
//          2E  Request                             FE      Relocation
//          30  Interrupt status (DHLT, IRT2-0)
//          32  Timer control  34 DMA0 control  36 DMA1 control
//          38  INT0 control  3A INT1  3C INT2  3E INT3
//          50-56  Timer 0 : count, max A, max B, mode/control
//          58-5E  Timer 1, the same
//          60 62 66  Timer 2 : count, max A, mode/control
//
//      Not done : the slave (iRMX) mode of the interrupt controller, cascade mode, the
//      timers' external clock and retrigger inputs (the Mindset's TMR IN pins are taken as
//      held high : the timers count), the PCB mapped into memory (logged), and the cycles
//      DMA takes from the CPU.
//
// *******************************************************************************************
// *******************************************************************************************

#include "common_module.h"
#include "cpu80186.h"
#include "cpu80186_peripherals.h"

P186STATE p186;
static P186BUS bus;                                                                 // The machine's, for DMA.

// *******************************************************************************************
//
//                                          Bits
//
// *******************************************************************************************

//
//      Interrupt source control registers (32-3E).
//
#define SRC_PRIORITY    (0x0007)                                                    // PR2-0 : 0 highest, 7 lowest
#define SRC_MASK        (0x0008)                                                    // MSK : masked
#define SRC_LEVEL       (0x0010)                                                    // LTM : level triggered (INT0-3)
#define SRC_CASCADE     (0x0020)                                                    // C : cascade (INT0, INT1 ; not done)
#define SRC_NESTED      (0x0040)                                                    // SFNM : special fully nested (INT0, INT1)
//
//      Timer mode / control registers.
//
#define TMR_EN          (0x8000)                                                    // Counting
#define TMR_INH         (0x4000)                                                    // EN is written only with this set
#define TMR_INT         (0x2000)                                                    // Interrupt at the maximum count
#define TMR_RIU         (0x1000)                                                    // Max B is in use (read only)
#define TMR_MC          (0x0020)                                                    // Maximum count reached
#define TMR_RTG         (0x0010)                                                    // Retrigger (input edges reset the count)
#define TMR_P           (0x0008)                                                    // Prescaled : count timer 2's ends
#define TMR_EXT         (0x0004)                                                    // External clock (TMR IN)
#define TMR_ALT         (0x0002)                                                    // Alternate max A and max B
#define TMR_CONT        (0x0001)                                                    // Continuous (else stop at the end)
//
//      DMA control words.
//
#define DMA_DEST_MEM    (0x8000)                                                    // Destination in memory (else I/O)
#define DMA_DEST_DEC    (0x4000)                                                    // Destination pointer : decrement,
#define DMA_DEST_INC    (0x2000)                                                    // increment (both, or neither : stays)
#define DMA_SRC_MEM     (0x1000)                                                    // Source in memory (else I/O)
#define DMA_SRC_DEC     (0x0800)
#define DMA_SRC_INC     (0x0400)
#define DMA_TC          (0x0200)                                                    // Stop when the count reaches 0
#define DMA_INT         (0x0100)                                                    // Interrupt when the count reaches 0
#define DMA_SYNC        (0x00C0)                                                    // 00 none, 40 source, 80 destination
#define DMA_TDRQ        (0x0010)                                                    // Requested by timer 2, not DRQ
#define DMA_CHG         (0x0004)                                                    // ST is written only with this set
#define DMA_ST          (0x0002)                                                    // Running
#define DMA_WORD        (0x0001)                                                    // Words (else bytes)

#define TIMER_CLOCK     (4)                                                         // CPU cycles a timer count
#define DMA_LIMIT       (0x10000)                                                   // Most transfers in one go, unsynchronised

//
//      Each source's bit in the mask, in-service and request registers, and the types
//      (vectors) of all but the timers (which have one each : 8, 18, 19).
//
static const uint8_t sourceBit[P186_SOURCES] = { 0x01,0x04,0x08,0x10,0x20,0x40,0x80 };
static const uint8_t sourceType[P186_SOURCES] = { 8,10,11,12,13,14,15 };
static const uint8_t timerType[3] = { 8,18,19 };

static void _P186Evaluate(void);

// *******************************************************************************************
//
//                                  The interrupt controller
//
// *******************************************************************************************

/**
 * @brief      Is a source asking for an interrupt (whether or not it is masked) ?
 *
 * @param[in]  s     The source, P186_SOURCE_xxx
 */
static bool _P186Requesting(int s) {
    if (s == P186_SOURCE_TIMER) return (p186.interruptStatus & 7) != 0;             // Any timer's IRT bit.
    if (s == P186_SOURCE_DMA0 || s == P186_SOURCE_DMA1) return (p186.dmaRequest & sourceBit[s]) != 0;
    int n = s - P186_SOURCE_INT0;                                                   // INT0-3 : the level, or the edge latch.
    if (p186.sourceControl[s] & SRC_LEVEL) return p186.input[n];
    return (p186.externalRequest & sourceBit[s]) != 0;
}

/**
 * @brief      The highest priority source in service : the lowest priority level, and in
 *             a tie the first in the fixed order (timer, DMA0, DMA1, INT0-3).
 *
 * @return     The source, or -1 if none is in service.
 */
static int _P186HighestInService(void) {
    int best = -1,bestLevel = 8;
    for (int s = 0;s < P186_SOURCES;s++) {
        int level = p186.sourceControl[s] & SRC_PRIORITY;
        if ((p186.inService & sourceBit[s]) && level < bestLevel) { best = s;bestLevel = level; }
    }
    return best;
}

/**
 * @brief      The source the CPU should be interrupted by now : requesting, not masked, at
 *             a level the priority mask lets through, and above (a lower level than) every
 *             source in service. A source in service can only interrupt itself in special
 *             fully nested mode (INT0, INT1).
 *
 * @return     The source, or -1 for none.
 */
static int _P186Pending(void) {
    int serviceLevel = 8;                                                           // The highest level in service.
    int inService = _P186HighestInService();
    if (inService >= 0) serviceLevel = p186.sourceControl[inService] & SRC_PRIORITY;
    int best = -1,bestLevel = 8;
    for (int s = 0;s < P186_SOURCES;s++) {
        uint16_t control = p186.sourceControl[s];
        int level = control & SRC_PRIORITY;
        if ((control & SRC_MASK) || level > (p186.priorityMask & 7) || !_P186Requesting(s)) continue;
        bool nested = (s == P186_SOURCE_INT0 || s == P186_SOURCE_INT1) && (control & SRC_NESTED) &&
                      (p186.inService & sourceBit[s]) && level <= serviceLevel;
        if ((level < serviceLevel || nested) && level < bestLevel) { best = s;bestLevel = level; }
    }
    return best;
}

/**
 * @brief      Set the CPU's INTR from whether an interrupt is pending.
 */
static void _P186Evaluate(void) {
    CPU86SetINTR(_P186Pending() >= 0);
}

/**
 * @brief      Take the pending interrupt : it goes in service, and its request is cleared
 *             (an edge, a DMA channel's, or the highest priority timer's IRT bit). As the
 *             CPU's acknowledge, or a read of the poll register.
 *
 * @param[in]  s     The source (from _P186Pending, not -1)
 *
 * @return     Its type.
 */
static uint8_t _P186Take(int s) {
    uint8_t type = sourceType[s];
    p186.inService |= sourceBit[s];
    if (s == P186_SOURCE_TIMER) {                                                   // Timer 0 first, then 1, then 2.
        for (int t = 0;t < 3;t++) {
            if (p186.interruptStatus & (1 << t)) {
                p186.interruptStatus &= ~(1 << t);
                type = timerType[t];
                break;
            }
        }
    } else if (s == P186_SOURCE_DMA0 || s == P186_SOURCE_DMA1) {
        p186.dmaRequest &= ~sourceBit[s];
    } else {
        p186.externalRequest &= ~sourceBit[s];                                      // (A level stays while its input does.)
    }
    _P186Evaluate();
    return type;
}

/**
 * @brief      The CPU acknowledges INTR (CPU86_INTA()) : the type of the pending interrupt,
 *             which goes in service.
 *
 * @return     The type (vector number).
 */
uint8_t P186Acknowledge(void) {
    int s = _P186Pending();
    if (s < 0) {                                                                    // Withdrawn before it was taken :
        LOG("80186 : interrupt acknowledged with none pending");                    // shouldn't happen, as INTR follows
        _P186Evaluate();                                                            // the requests at once.
        return 7;
    }
    return _P186Take(s);
}

/**
 * @brief      An end of interrupt (a write to EOI) : non specific (bit 15) clears the
 *             highest priority source in service ; specific clears the source of the type
 *             in bits 4-0 (8 for all the timers).
 *
 * @param[in]  data  What was written
 */
static void _P186EndOfInterrupt(uint16_t data) {
    int s = -1;
    if (data & 0x8000) {
        s = _P186HighestInService();
    } else {
        int type = data & 0x1F;
        for (int i = 0;i < P186_SOURCES;i++) if (sourceType[i] == type) s = i;
    }
    if (s >= 0) p186.inService &= ~sourceBit[s];
    _P186Evaluate();
}

/**
 * @brief      INT0-INT3 change (high is asserted). A rise latches a request for an edge
 *             triggered input ; a level triggered one requests while it is high.
 *
 * @param[in]  n         0-3
 * @param[in]  asserted  The input's level
 */
void P186SetInput(int n,bool asserted) {
    if (n < 0 || n > 3 || p186.input[n] == asserted) return;
    if (asserted) p186.externalRequest |= sourceBit[P186_SOURCE_INT0 + n];
    p186.input[n] = asserted;
    _P186Evaluate();
}

// *******************************************************************************************
//
//                                          DMA
//
// *******************************************************************************************

/**
 * @brief      Read a byte or word for a DMA transfer.
 *
 * @param[in]  address  20 bit address, or 16 bit port
 * @param[in]  memory   true for memory
 * @param[in]  word     true for a word
 */
static uint16_t _P186DMARead(uint32_t address,bool memory,bool word) {
    if (!memory) {
        return word ? bus.readIO16((uint16_t)address) : bus.readIO((uint16_t)address);
    }
    uint16_t data = bus.readMemory(address & 0xFFFFF);
    if (word) data |= bus.readMemory((address + 1) & 0xFFFFF) << 8;
    return data;
}

/**
 * @brief      Write a byte or word for a DMA transfer.
 */
static void _P186DMAWrite(uint32_t address,bool memory,bool word,uint16_t data) {
    if (!memory) {
        if (word) bus.writeIO16((uint16_t)address,data); else bus.writeIO((uint16_t)address,(uint8_t)data);
        return;
    }
    bus.writeMemory(address & 0xFFFFF,(uint8_t)data);
    if (word) bus.writeMemory((address + 1) & 0xFFFFF,(uint8_t)(data >> 8));
}

/**
 * @brief      Step a DMA pointer : by the size, up or down (both or neither : it stays).
 *
 * @param[in]  pointer  The pointer
 * @param[in]  inc      Its increment bit set
 * @param[in]  dec      Its decrement bit set
 * @param[in]  size     1 or 2
 */
static uint32_t _P186DMAStep(uint32_t pointer,bool inc,bool dec,int size) {
    if (inc && !dec) pointer += size;
    if (dec && !inc) pointer -= size;
    return pointer & 0xFFFFF;
}

/**
 * @brief      One DMA transfer : read the source, write the destination, step the
 *             pointers, count down. At a count of 0 : an interrupt (INT), and the channel
 *             stops (TC).
 *
 * @param[in]  ch    The channel
 */
static void _P186DMATransfer(int ch) {
    P186DMA *d = &p186.dma[ch];
    uint16_t c = d->control;
    bool word = (c & DMA_WORD) != 0;
    uint16_t data = _P186DMARead(d->source,(c & DMA_SRC_MEM) != 0,word);
    _P186DMAWrite(d->destination,(c & DMA_DEST_MEM) != 0,word,data);
    d->source = _P186DMAStep(d->source,(c & DMA_SRC_INC) != 0,(c & DMA_SRC_DEC) != 0,word ? 2 : 1);
    d->destination = _P186DMAStep(d->destination,(c & DMA_DEST_INC) != 0,(c & DMA_DEST_DEC) != 0,word ? 2 : 1);
    d->count--;
    if (d->count == 0) {
        if (c & DMA_INT) {
            p186.dmaRequest |= sourceBit[P186_SOURCE_DMA0 + ch];
            _P186Evaluate();
        }
        if (c & DMA_TC) d->control &= ~DMA_ST;
    }
}

/**
 * @brief      Run a channel's transfers while it can : unsynchronised, until the count
 *             ends it (or DMA_LIMIT, if TC is not set) ; synchronised to the source or the
 *             destination, while its DRQ is asserted (which the device drops as it is
 *             served). Timer 2 requested channels are run by the timer.
 *
 * @param[in]  ch    The channel
 */
static void _P186DMARun(int ch) {
    if (p186.inDMA) return;                                                         // (A transfer's device changed a DRQ :
    p186.inDMA = true;                                                              // the loop in progress sees it.)
    P186DMA *d = &p186.dma[ch];
    int done = 0;
    while ((d->control & DMA_ST) && !(d->control & DMA_TDRQ)) {
        bool synchronised = (d->control & DMA_SYNC) != 0;
        if (synchronised && !d->request) break;
        if (!synchronised && done >= DMA_LIMIT) {
            LOG("80186 : DMA %d unsynchronised without TC, stopped after %d transfers",ch,done);
            break;
        }
        _P186DMATransfer(ch);
        done++;
    }
    p186.inDMA = false;
}

/**
 * @brief      DRQ0 or DRQ1 changes. Asserted, a synchronised channel transfers.
 *
 * @param[in]  channel   0 or 1
 * @param[in]  asserted  The level
 */
void P186SetDMARequest(int channel,bool asserted) {
    if (channel < 0 || channel > 1) return;
    p186.dma[channel].request = asserted;
    if (asserted) _P186DMARun(channel);
}

// *******************************************************************************************
//
//                                          Timers
//
// *******************************************************************************************

/**
 * @brief      The count a timer is going up to now : max A, or max B when alternating and
 *             B is in use. A maximum of 0 is 65536.
 */
static uint32_t _P186TimerMax(int t) {
    P186TIMER *tm = &p186.timer[t];
    uint16_t max = (t < 2 && (tm->control & TMR_ALT) && (tm->control & TMR_RIU)) ? tm->maxB : tm->maxA;
    return max ? max : 0x10000;
}

/**
 * @brief      Counts to the timer's next end : from the count up to the maximum (where it
 *             goes back to 0), or, if it is past the maximum, round through 0 to it.
 */
static uint32_t _P186TimerToGo(int t) {
    uint32_t max = _P186TimerMax(t),count = p186.timer[t].count;
    return (count < max) ? max - count : 0x10000 - count + max;
}

/**
 * @brief      Count a timer on : each time it reaches its maximum, the count goes to 0, MC
 *             is set, it asks for an interrupt (INT), changes to the other maximum (ALT),
 *             and stops if not continuous (after B, when alternating).
 *
 * @param[in]  t      The timer
 * @param[in]  ticks  Counts
 *
 * @return     The times it reached its maximum.
 */
static uint32_t _P186TimerRun(int t,uint32_t ticks) {
    P186TIMER *tm = &p186.timer[t];
    uint32_t ends = 0;
    while (ticks > 0 && (tm->control & TMR_EN)) {
        uint32_t toGo = _P186TimerToGo(t);
        if (ticks < toGo) {                                                         // Not there yet.
            tm->count += ticks;
            break;
        }
        ticks -= toGo;                                                              // At the maximum.
        tm->count = 0;
        ends++;
        tm->control |= TMR_MC;
        if (tm->control & TMR_INT) p186.interruptStatus |= (1 << t);
        if (t < 2 && (tm->control & TMR_ALT)) {                                     // Alternating : A, B, A ...
            bool wasB = (tm->control & TMR_RIU) != 0;
            tm->control ^= TMR_RIU;
            if (wasB && !(tm->control & TMR_CONT)) tm->control &= ~TMR_EN;
        } else if (!(tm->control & TMR_CONT)) {
            tm->control &= ~TMR_EN;
        } else {                                                                    // Continuous, one maximum : the rest of
            uint32_t max = _P186TimerMax(t);                                        // the ticks at once.
            ends += ticks / max;
            tm->count = (uint16_t)(ticks % max);
            ticks = 0;
        }
    }
    return ends;
}

/**
 * @brief      Is a timer counting the CPU's clock (or timer 2's ends) ? Not with an
 *             external clock, which the Mindset doesn't give.
 */
static inline bool _P186TimerCounting(int t) {
    uint16_t c = p186.timer[t].control;
    return (c & TMR_EN) && !(c & TMR_EXT);
}

/**
 * @brief      Count the timers on : timer 2 first, as timers 0 and 1 can count its ends
 *             (P), as can a DMA channel (TDRQ : one transfer each).
 *
 * @param[in]  ticks  Counts (CPU cycles / 4)
 */
static void _P186TimersAdvance(uint32_t ticks) {
    uint16_t before = p186.interruptStatus;
    uint32_t ends2 = _P186TimerCounting(2) ? _P186TimerRun(2,ticks) : 0;
    for (int ch = 0;ch < 2 && ends2 > 0;ch++) {
        P186DMA *d = &p186.dma[ch];
        for (uint32_t i = 0;i < ends2 && (d->control & DMA_ST) && (d->control & DMA_TDRQ);i++) _P186DMATransfer(ch);
    }
    for (int t = 0;t < 2;t++) {
        if (_P186TimerCounting(t)) _P186TimerRun(t,(p186.timer[t].control & TMR_P) ? ends2 : ticks);
    }
    if (p186.interruptStatus != before) _P186Evaluate();
}

/**
 * @brief      Bring the timers up to the CPU's cycle count.
 *
 * @param[in]  now   The CPU's cycles since the reset (CPU86CyclesNow())
 */
void P186Sync(uint64_t now) {
    if (now <= p186.lastSync) {                                                     // (Nothing new, or the CPU reset.)
        p186.lastSync = now;
        return;
    }
    uint64_t total = (now - p186.lastSync) + p186.residue;
    p186.lastSync = now;
    p186.residue = (int)(total % TIMER_CLOCK);
    uint64_t ticks = total / TIMER_CLOCK;
    while (ticks > 0) {                                                             // (In 32 bit pieces : a very long time
        uint32_t piece = (ticks > 0x7FFFFFFF) ? 0x7FFFFFFF : (uint32_t)ticks;       // stopped in the debugger.)
        _P186TimersAdvance(piece);
        ticks -= piece;
    }
}

/**
 * @brief      CPU cycles until a timer next does something the CPU must see on time : an
 *             interrupt, or a DMA request (timer 2, or timer 2 driving a timer that
 *             interrupts). A timer that counts timer 2's ends is worked out to its own end,
 *             not stopped for at each of timer 2's : the Mindset's BIOS has timer 2 end
 *             about 1000 times a frame, and each stop costs the board about 2us.
 *
 * @param[in]  now   The CPU's cycles (the timers are as they were at the last P186Sync())
 *
 * @return     Cycles ; 0xFFFFFFFF if no timer will.
 */
uint32_t P186CyclesToEvent(uint64_t now) {
    uint64_t best = 0xFFFFFFFF;
    for (int t = 0;t < 3;t++) {
        if (!_P186TimerCounting(t)) continue;
        uint16_t c = p186.timer[t].control;
        if (t < 2 && (c & TMR_P)) {                                                 // Counting timer 2's ends : its time.
            if ((c & TMR_INT) && _P186TimerCounting(2)) {
                uint64_t ticks = (uint64_t)_P186TimerToGo(2) + (uint64_t)(_P186TimerToGo(t) - 1) * _P186TimerMax(2);
                uint64_t cycles = (ticks - 1) * TIMER_CLOCK + (TIMER_CLOCK - p186.residue);
                if (cycles < best) best = cycles;
            }
            continue;
        }
        bool needed = (c & TMR_INT) != 0;
        if (t == 2) {
            needed = needed ||
                     ((p186.dma[0].control & (DMA_ST | DMA_TDRQ)) == (DMA_ST | DMA_TDRQ)) ||
                     ((p186.dma[1].control & (DMA_ST | DMA_TDRQ)) == (DMA_ST | DMA_TDRQ));
        }
        if (!needed) continue;
        uint64_t cycles = (uint64_t)(_P186TimerToGo(t) - 1) * TIMER_CLOCK + (TIMER_CLOCK - p186.residue);
        if (cycles < best) best = cycles;
    }
    if (best == 0xFFFFFFFF) return 0xFFFFFFFF;
    uint64_t since = (now > p186.lastSync) ? now - p186.lastSync : 0;               // Some of that may have gone already.
    return (best > since) ? (uint32_t)(best - since) : 0;
}

// *******************************************************************************************
//
//                                  The control block registers
//
// *******************************************************************************************

/**
 * @brief      Set the relocation register : where the PCB is (bits 11-0 are address bits
 *             19-8 ; bit 12 puts it in memory), and the ESC trap (bit 15).
 */
static void _P186Relocate(uint16_t data) {
    p186.relocation = data;
    p186.inMemory = (data & 0x1000) != 0;
    p186.base = p186.inMemory ? ((uint32_t)(data & 0xFFF) << 8) : ((uint32_t)(data & 0xFF) << 8);
    cpu86.escTrap = (data & 0x8000) != 0;
    if (p186.inMemory) LOG("80186 : the PCB moved into memory at %05X : not done",(unsigned)p186.base);
    if (data & 0x4000) LOG("80186 : interrupt controller slave (iRMX) mode : not done");
}

/**
 * @brief      The request register : each source asking, by its bit.
 */
static uint16_t _P186RequestRegister(void) {
    uint16_t r = 0;
    for (int s = 0;s < P186_SOURCES;s++) if (_P186Requesting(s)) r |= sourceBit[s];
    return r;
}

/**
 * @brief      Read a PCB register.
 *
 * @param[in]  offset  The offset (00-FE)
 * @param[in]  now     The CPU's cycle count, for the timers
 *
 * @return     Its value.
 */
uint16_t P186Read(uint16_t offset,uint64_t now) {
    P186Sync(now);
    offset &= 0xFE;
    switch (offset) {
        case 0x24: case 0x26: {                                                     // Poll (takes the interrupt), poll
            int s = _P186Pending();                                                 // status (doesn't) : INTREQ and type.
            if (s < 0) return 0;
            if (offset == 0x24) return 0x8000 | _P186Take(s);
            uint8_t type = sourceType[s];
            if (s == P186_SOURCE_TIMER) {
                for (int t = 2;t >= 0;t--) if (p186.interruptStatus & (1 << t)) type = timerType[t];
            }
            return 0x8000 | type;
        }
        case 0x28: {                                                                // Mask : each source's MSK.
            uint16_t m = 0;
            for (int s = 0;s < P186_SOURCES;s++) if (p186.sourceControl[s] & SRC_MASK) m |= sourceBit[s];
            return m;
        }
        case 0x2A: return p186.priorityMask;
        case 0x2C: return p186.inService;
        case 0x2E: return _P186RequestRegister();
        case 0x30: return p186.interruptStatus;
        case 0x32: case 0x34: case 0x36: case 0x38: case 0x3A: case 0x3C: case 0x3E:
            return p186.sourceControl[(offset - 0x32) >> 1];

        case 0x50: case 0x58: case 0x60: return p186.timer[(offset - 0x50) >> 3].count;
        case 0x52: case 0x5A: case 0x62: return p186.timer[(offset - 0x50) >> 3].maxA;
        case 0x54: case 0x5C: return p186.timer[(offset - 0x50) >> 3].maxB;
        case 0x56: case 0x5E: case 0x66: return p186.timer[(offset - 0x50) >> 3].control;

        case 0xA0: case 0xA2: case 0xA4: case 0xA6: case 0xA8:
            return p186.chipSelect[(offset - 0xA0) >> 1];

        case 0xC0: case 0xD0: return p186.dma[(offset >> 4) & 1].source & 0xFFFF;
        case 0xC2: case 0xD2: return p186.dma[(offset >> 4) & 1].source >> 16;
        case 0xC4: case 0xD4: return p186.dma[(offset >> 4) & 1].destination & 0xFFFF;
        case 0xC6: case 0xD6: return p186.dma[(offset >> 4) & 1].destination >> 16;
        case 0xC8: case 0xD8: return p186.dma[(offset >> 4) & 1].count;
        case 0xCA: case 0xDA: return p186.dma[(offset >> 4) & 1].control;

        case 0xFE: return p186.relocation;
    }
    return 0;                                                                       // (Not a register : EOI reads 0.)
}

/**
 * @brief      Write a PCB register.
 *
 * @param[in]  offset  The offset (00-FE)
 * @param[in]  data    The word
 * @param[in]  now     The CPU's cycle count, for the timers
 */
void P186Write(uint16_t offset,uint16_t data,uint64_t now) {
    P186Sync(now);
    offset &= 0xFE;
    if ((offset >= 0x50 && offset <= 0x66) || offset == 0xCA || offset == 0xDA) {   // A timer, or a DMA channel's control :
        CPU86StopExecution();                                                       // the machine works out again how long
    }                                                                               // the CPU can run for.
    switch (offset) {
        case 0x22: _P186EndOfInterrupt(data);break;
        case 0x28:                                                                  // Mask : each source's MSK.
            for (int s = 0;s < P186_SOURCES;s++) {
                if (data & sourceBit[s]) p186.sourceControl[s] |= SRC_MASK; else p186.sourceControl[s] &= ~SRC_MASK;
            }
            _P186Evaluate();
            break;
        case 0x2A: p186.priorityMask = data & 7;_P186Evaluate();break;
        case 0x2C: p186.inService = data & 0xFD;_P186Evaluate();break;
        case 0x2E:                                                                  // Request : the DMA and edge latches can
            p186.dmaRequest = data & 0x0C;                                          // be set or cleared.
            p186.externalRequest = data & 0xF0;
            _P186Evaluate();
            break;
        case 0x30:                                                                  // Interrupt status : DHLT, the timers'.
            p186.interruptStatus = data & 0x8007;
            _P186Evaluate();
            break;
        case 0x32: case 0x34: case 0x36:                                            // Timer, DMA : priority and mask.
            p186.sourceControl[(offset - 0x32) >> 1] = data & (SRC_PRIORITY | SRC_MASK);
            _P186Evaluate();
            break;
        case 0x38: case 0x3A:                                                       // INT0, INT1 : and LTM, C, SFNM.
            p186.sourceControl[(offset - 0x32) >> 1] = data & 0x7F;
            if (data & SRC_CASCADE) LOG("80186 : cascade mode for INT%d : not done",(offset - 0x38) >> 1);
            _P186Evaluate();
            break;
        case 0x3C: case 0x3E:                                                       // INT2, INT3 : and LTM.
            p186.sourceControl[(offset - 0x32) >> 1] = data & 0x1F;
            _P186Evaluate();
            break;

        case 0x50: case 0x58: case 0x60: p186.timer[(offset - 0x50) >> 3].count = data;break;
        case 0x52: case 0x5A: case 0x62: p186.timer[(offset - 0x50) >> 3].maxA = data;break;
        case 0x54: case 0x5C: p186.timer[(offset - 0x50) >> 3].maxB = data;break;
        case 0x56: case 0x5E: case 0x66: {                                          // Mode / control : EN only with INH,
            int t = (offset - 0x50) >> 3;                                           // RIU is read only, INH isn't kept.
            uint16_t old = p186.timer[t].control;
            uint16_t c = (data & ~(TMR_INH | TMR_RIU)) | (old & TMR_RIU);
            if (!(data & TMR_INH)) c = (c & ~TMR_EN) | (old & TMR_EN);
            if (t == 2) c &= (TMR_EN | TMR_INT | TMR_MC | TMR_CONT);                // (Timer 2 has no more.)
            if ((c & TMR_EXT) && (c & TMR_EN)) LOG("80186 : timer %d on an external clock : it won't count",t);
            p186.timer[t].control = c;
            break;
        }

        case 0xA0: case 0xA2: case 0xA4: case 0xA6: case 0xA8:
            p186.chipSelect[(offset - 0xA0) >> 1] = data;
            break;

        case 0xC0: case 0xD0: {
            P186DMA *d = &p186.dma[(offset >> 4) & 1];
            d->source = (d->source & 0xF0000) | data;
            break;
        }
        case 0xC2: case 0xD2: {
            P186DMA *d = &p186.dma[(offset >> 4) & 1];
            d->source = (d->source & 0xFFFF) | ((uint32_t)(data & 0xF) << 16);
            break;
        }
        case 0xC4: case 0xD4: {
            P186DMA *d = &p186.dma[(offset >> 4) & 1];
            d->destination = (d->destination & 0xF0000) | data;
            break;
        }
        case 0xC6: case 0xD6: {
            P186DMA *d = &p186.dma[(offset >> 4) & 1];
            d->destination = (d->destination & 0xFFFF) | ((uint32_t)(data & 0xF) << 16);
            break;
        }
        case 0xC8: case 0xD8: p186.dma[(offset >> 4) & 1].count = data;break;
        case 0xCA: case 0xDA: {                                                     // Control : ST only with CHG. Then
            int ch = (offset >> 4) & 1;                                             // run what it can.
            P186DMA *d = &p186.dma[ch];
            uint16_t c = data & ~DMA_CHG;
            if (!(data & DMA_CHG)) c = (c & ~DMA_ST) | (d->control & DMA_ST);
            d->control = c;
            _P186DMARun(ch);
            break;
        }

        case 0xFE: _P186Relocate(data);break;
    }
}

// *******************************************************************************************
//
//                                      Starting
//
// *******************************************************************************************

/**
 * @brief      Give the bus the DMA channels use.
 *
 * @param[in]  machineBus  The machine's functions (copied)
 */
void P186Initialise(const P186BUS *machineBus) {
    bus = *machineBus;
}

/**
 * @brief      Reset, as the chip does : the PCB at FF00 in I/O, every interrupt source
 *             masked at the lowest priority, nothing in service or requested, the timers and
 *             DMA stopped.
 */
void P186Reset(void) {
    memset(&p186,0,sizeof(p186));
    _P186Relocate(0x20FF);
    p186.chipSelect[0] = 0xFFFB;                                                    // UMCS : the top 1K, at reset.
    for (int s = 0;s < P186_SOURCES;s++) p186.sourceControl[s] = SRC_MASK | SRC_PRIORITY;
    p186.priorityMask = 7;
    p186.lastSync = 0;
    CPU86SetINTR(false);
}
