// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      csp.c
//      Purpose :   The custom sound processor (CSP) : the Mindset's synthesiser
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The CSP is an 8042 with its own ROM (sound-8042.rom). The ROM isn't run : this does
//      what its program does, worked out from documents/disassembly/sound-8042.lst. (Only
//      its two tables are used : the sine wave at 300, and 200-2FF, which is really code,
//      but which the noise generator uses as its random numbers.)
//
//      What the 80186 sends : a byte to the command address (A0 = 1) is kept as an address
//      in the 8042's 128 bytes of RAM ; a byte to the data address (A0 = 0) is written there
//      (2D3-2DE). So every "register" is a variable of the program :
//
//          00,01  02,03    Voices 1, 2 : the frequency, low and high
//          04,05  06,07    Voices 1, 2 : the phase
//          1B              The tick, 31 down to 0 : one job is done in each, below
//          1C-1F           The volumes, voices 1-4 (mode 3 : 1C for all)
//          20-23 ... 2C-2F Voices 3, 4 (and in mode 3, 5, 6) : frequency low, phase low,
//                          frequency high, phase high
//          30-37           Voices 1-4 : attack and decay ; or AM's speed and its phase
//          38,39  3A,3B    Voices 1, 2 : FM's speed and its phase ; or the ramp, low and high
//          40,41  42,43    Mode 2, voices 1, 2 : the noise mask and the sine table mask
//          50              The mode wanted : bit 0 mode 1 (music), bit 1 mode 2 (effects),
//                          bit 2 mode 3 (max voice), bit 3 mode 4 (see-through)
//          51              Control 1 : bits 0,2,4,6 start attack/decay, voices 1-4
//          52              Control 2 : bits 0-3 AM, 4-5 FM, 6-7 ramp
//          53              Attack/decay now : bits 0,2,4,6 rising, 1,3,5,7 (then) falling
//          70-72           The noise generator
//
//      The program is a loop, which steps every voice once : adds its frequency to its
//      phase, puts the sine of the phase's high byte on P1 and its volume on P2. The DAC's
//      output is (P1 - 80) * P2, so the voices take turns at it, and the ear (and the
//      amplifier) adds them up. How long each has is below ; for 3 cycles after P1 changes,
//      P2 is still the last voice's volume. This works out the average over the loop.
//
//      The loop takes 81 cycles in mode 1, 98 in mode 2 and 80 in mode 3 (and in modes 1 and
//      2 up to 13 more when its job has something to do, on the end). The guide's
//      pitches (frequency / 6.5536, or 8.0282 in mode 2) are for loops 10,000 and 8,163
//      times a second, so a cycle is 1.25 microseconds : a 12MHz clock, divided by 15.
//
// *******************************************************************************************
// *******************************************************************************************

#include "mindset_module_local.h"

#define P1_SILENT       (0x80)                                                      // The middle of the sine wave.
#define CROSSOVER       (3)                                                         // Cycles with the new P1, the old P2.

#define MODE_IDLE       (0)                                                         // No mode : waiting for one.
#define MODE_MUSIC      (1)
#define MODE_EFFECTS    (2)
#define MODE_MAX_VOICE  (3)
#define MODE_THROUGH    (4)

#define IDLE_CYCLES     (12)                                                        // A pass of the loops that only wait.
#define THROUGH_CYCLES  (6)

static const uint8_t *sine;                                                         // The ROM's tables.
static const uint8_t *noise;

/**
 * @brief      Give the CSPs their ROM (for its tables).
 *
 * @param[in]  rom   The 2K of sound-8042.rom
 */
void CSPSetROM(const uint8_t *rom) {
    noise = rom + 0x200;
    sine = rom + 0x300;
}

/**
 * @brief      Reset a CSP : RAM cleared, no mode. (The real P1 and P2 reset to FF, full
 *             volume ; here it is silent, rather than start with a thump.)
 */
void CSPReset(CSP *c) {
    memset(c,0,sizeof(CSP));
    c->ram[0x1B] = 0x1F;
    c->p1 = P1_SILENT;
}

/**
 * @brief      A byte from the 80186.
 *
 * @param      c        The CSP
 * @param[in]  command  To the command address (an address in the RAM), else data for it
 * @param[in]  data     The byte
 */
void CSPWrite(CSP *c,bool command,uint8_t data) {
    if (command) c->address = data; else c->ram[c->address & 0x7F] = data;
}

// *******************************************************************************************
//
//                                      The jobs
//
// *******************************************************************************************

/**
 * @brief      The job for this tick, in modes 1 and 2 : each is done once in 32 loops, so
 *             about every 3.2ms.
 *
 * @param      c     The CSP
 * @param[in]  tick  The tick (the ROM's tables of where to go are at 100 and 200)
 *
 * @return     How many cycles longer the loop is for it (counted from the listing).
 */
static int _CSPJob(CSP *c,int tick) {
    uint8_t *r = c->ram;
    if (tick >= 0x01 && tick <= 0x08) {                                             // 1-8 : attack, decay, each voice.
        int v = (tick - 1) >> 1;
        uint8_t *volume = &r[0x1C + v];
        if (tick & 1) {
            if (r[0x53] & (1 << (v * 2))) {                                         // Rising, till it would overflow :
                int sum = *volume + r[0x30 + v * 2];                                // then falling.
                if (sum > 0xFF) { r[0x53] ^= (3 << (v * 2));return 12; }
                *volume = (uint8_t)sum;
                return 7;
            }
        } else if (r[0x53] & (2 << (v * 2))) {                                      // Falling, (by one more than the
            int left = *volume - r[0x31 + v * 2] - 1;                               // decay) till it would pass 0.
            if (left < 0) { r[0x53] &= ~(2 << (v * 2));return 13; }
            *volume = (uint8_t)left;
            return 8;
        }
    } else if (tick >= 0x09 && tick <= 0x0C) {                                      // 9-C : AM, each voice : its volume
        int v = tick - 0x09;                                                        // is half a second sine wave.
        if (r[0x52] & (1 << v)) {
            r[0x31 + v * 2] += r[0x30 + v * 2];
            r[0x1C + v] = sine[r[0x31 + v * 2]] >> 1;
            return 10;
        }
    } else if (tick == 0x0D || tick == 0x0E) {                                      // D,E : FM, voices 1, 2 : a sine wave
        int v = tick - 0x0D;                                                        // is the frequency's low byte.
        if (r[0x52] & (0x10 << v)) {
            r[0x39 + v * 2] += r[0x38 + v * 2];
            r[v * 2] = sine[r[0x39 + v * 2]];
            return 9;
        }
    } else if (tick == 0x0F || tick == 0x10) {                                      // F,10 : the ramp, voices 1, 2, added
        int v = tick - 0x0F;                                                        // to the frequency.
        if (r[0x52] & (0x40 << v)) {
            int f = (r[v * 2] | (r[v * 2 + 1] << 8)) + (r[0x38 + v * 2] | (r[0x39 + v * 2] << 8));
            r[v * 2] = (uint8_t)f;
            r[v * 2 + 1] = (uint8_t)(f >> 8);
            return 11;
        }
    } else if (tick >= 0x11 && tick <= 0x14) {                                      // 11-14 : attack/decay asked for : start
        int v = tick - 0x11;                                                        // it rising, and the request is done.
        if (r[0x51] & (1 << (v * 2))) {
            r[0x51] &= ~(1 << (v * 2));
            r[0x53] = (uint8_t)((r[0x53] | (1 << (v * 2))) & ~(2 << (v * 2)));
            return 11;
        }
    } else if (tick == 0x15) {                                                      // 15 : a new mode ?
        if (r[0x50] != 0) c->mode = MODE_IDLE;
        return 1;
    } else if (tick == 0x00) {                                                      // 0 : the last. Start again.
        r[0x1B] = 0x20;
    }
    return 0;
}

// *******************************************************************************************
//
//                                      The voices
//
// *******************************************************************************************

/**
 * @brief      Put a voice on the DAC, for its share of the loop.
 *
 * @param      c       The CSP
 * @param[in]  wave    P1, its place in its wave
 * @param[in]  volume  P2, its volume
 * @param[in]  cycles  How long until the next voice's P1
 *
 * @return     What to add to the loop's total : its output, times how long it was there
 */
static inline int32_t _CSPOutput(CSP *c,uint8_t wave,uint8_t volume,int cycles) {
    int32_t total = (wave - P1_SILENT) * (c->p2 * CROSSOVER + volume * cycles);
    c->p1 = wave;
    c->p2 = volume;
    return total;
}

/**
 * @brief      Step a voice kept as voices 3 to 6 are : its phase has its frequency added.
 *
 * @param      v     Its four bytes : frequency low, phase low, frequency high, phase high
 *
 * @return     The phase's high byte.
 */
static inline uint8_t _CSPStepVoice(uint8_t *v) {
    int low = v[1] + v[0];
    v[1] = (uint8_t)low;
    v[3] = (uint8_t)(v[3] + v[2] + (low >> 8));
    return v[3];
}

/**
 * @brief      Step voice 1 or 2, kept as two 16 bit words, 4 bytes apart.
 *
 * @param      r      The RAM
 * @param[in]  v      0 or 1
 * @param[in]  flip   XORed into the frequency's high byte (mode 2's noise), or 0
 *
 * @return     The phase's high byte.
 */
static inline uint8_t _CSPStepWord(uint8_t *r,int v,uint8_t flip) {
    uint8_t *f = r + v * 2;
    int low = f[4] + f[0];
    f[4] = (uint8_t)low;
    f[5] = (uint8_t)(f[5] + (f[1] ^ flip) + (low >> 8));
    return f[5];
}

/**
 * @brief      Is the CSP waiting for a mode, and none asked for ? (Until the 80186 writes to
 *             it, its output stays the same.)
 *
 * @param      c      The CSP
 * @param      level  Set to its output, if so
 */
bool CSPIsIdle(CSP *c,int *level) {
    if (c->mode != MODE_IDLE || (c->ram[0x50] & 0x0F) != 0) return false;
    *level = (c->p1 - P1_SILENT) * c->p2;
    return true;
}

/**
 * @brief      One pass of the CSP's loop.
 *
 * @param      c      The CSP
 * @param      level  Set to the average output over it, -32640 to 32385
 *
 * @return     How long it took, in the CSP's cycles (800,000 a second)
 */
int CSPStep(CSP *c,int *level) {
    uint8_t *r = c->ram;
    int32_t total = 0;
    int cycles = IDLE_CYCLES;
    int extra;

    if (c->mode == MODE_IDLE) {                                                     // Waiting (01C-027) : the first mode
        if (r[0x50] & 0x0F) {                                                       // bit set starts that mode.
            c->mode = __builtin_ctz(r[0x50]) + 1;
            r[0x50] = 0;
            if (c->mode == MODE_EFFECTS) r[0x41] = r[0x43] = 0xFF;                  // (Whole sine waves.)
            if (c->mode == MODE_THROUGH) c->p2 = 0x80;                              // (Half volume.)
        }
        *level = (c->p1 - P1_SILENT) * c->p2;                                       // (The DAC stays as it was.)
        return cycles;
    }

    switch(c->mode) {
        case MODE_MUSIC:                                                            // 17E : in this order.
            total += _CSPOutput(c,sine[_CSPStepWord(r,0,0)],r[0x1C],15);
            total += _CSPOutput(c,sine[_CSPStepVoice(r + 0x20)],r[0x1E],14);
            total += _CSPOutput(c,sine[_CSPStepVoice(r + 0x24)],r[0x1F],15);
            total += _CSPOutput(c,sine[_CSPStepWord(r,1,0)],r[0x1D],25);
            r[0x1B]--;
            extra = _CSPJob(c,r[0x1B]);
            cycles = 81 + extra;
            total += (c->p1 - P1_SILENT) * c->p2 * extra;                           // (The last voice stays for it.)
            break;

        case MODE_EFFECTS:                                                          // 286 : three voices, and the noise.
            total += _CSPOutput(c,sine[_CSPStepWord(r,0,r[0x72] & r[0x40]) & r[0x41]],r[0x1C],22);
            total += _CSPOutput(c,sine[_CSPStepWord(r,1,r[0x72] & r[0x42]) & r[0x43]],r[0x1D],16);
            total += _CSPOutput(c,sine[_CSPStepVoice(r + 0x20)],r[0x1E],51);
            r[0x71] += r[0x70];                                                     // The next random number.
            r[0x72] = noise[r[0x71]];
            r[0x70] ^= r[0x72];
            r[0x1B]--;
            extra = _CSPJob(c,r[0x1B]);
            cycles = 98 + extra;
            total += (c->p1 - P1_SILENT) * c->p2 * extra;
            break;

        case MODE_MAX_VOICE: {                                                      // 402 : six, the phase itself the wave (a
            static const uint8_t held[6] = { 8,14,12,12,12,22 };                    // ramp), and one volume.
            uint8_t wave[6] = { _CSPStepWord(r,0,0),_CSPStepWord(r,1,0),_CSPStepVoice(r + 0x20),
                                _CSPStepVoice(r + 0x24),_CSPStepVoice(r + 0x28),_CSPStepVoice(r + 0x2C) };
            cycles = 80;
            for (int v = 0;v < 6;v++) total += (wave[v] - P1_SILENT) * c->p2 * held[v];
            total += (wave[5] - P1_SILENT) * (r[0x1C] - c->p2) * (held[5] - CROSSOVER);  // (The volume is set last.)
            c->p1 = wave[5];
            c->p2 = r[0x1C];
            if (r[0x50] != 0) c->mode = MODE_IDLE;
            break;
        }

        case MODE_THROUGH:                                                          // 452 : the address byte is the DAC's.
            cycles = THROUGH_CYCLES;
            c->p1 = c->address;
            total = (c->p1 - P1_SILENT) * c->p2 * cycles;
            if (r[0x50] != 0) c->mode = MODE_IDLE;
            break;
    }
    *level = total / cycles;
    return cycles;
}
