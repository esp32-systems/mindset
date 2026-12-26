// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      audio.c
//      Purpose :   The Mindset's sound : its two CSPs on the bus, and their output played
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      There are two sound processors (csp.c), each a UPI-41 to the 80186 : data at one
//      even port, command and status at the next.
//
//          82A0,82A2       The main board's
//          8080,8082       The stereo module's, in the first of the six module bays. (While
//                          the supervisory 8042 has the bays show their IDs, it reads 13 :
//                          the BIOS looks for that, F800:0284.) The other bays are empty.
//
//      Their status : bit 1 is the input buffer full, until the CSP's interrupt has taken
//      the byte, 9 of its cycles (11 microseconds) later ; bit 3 is whether it was a
//      command. They never send anything back.
//
//      The sound is made up to the present (_AUDSync) just before each write to a CSP, so
//      each change is heard where it happened (see-through mode makes sound only by its
//      writes), and at the end of each frame. Both are averaged over each sample's time :
//      time here is in 12MHz ticks, 2 to an 80186 cycle, 15 to a CSP's cycle and 250 to a
//      sample at 48kHz, so it all comes out whole.
//
//      The samples go through a queue, as the sound output takes them from its own task (or
//      SDL's thread). The machine's clock and the sound's are never quite the same, so now
//      and then a sample is left out, or repeated, to keep the queue about half full.
//
//      On its own the main board's CSP is on both sides ; once the stereo module has been
//      used, the main board's is the left and the module's the right.
//
// *******************************************************************************************
// *******************************************************************************************

#include "mindset_module_local.h"
#include "sound_module.h"

#define SAMPLE_RATE         (48000)                                                 // The sound output's, on both.
#define TICKS_PER_CPU       (2)                                                     // 12MHz ticks, as above.
#define TICKS_PER_CSP       (12000000 / CSP_HZ)
#define TICKS_PER_SAMPLE    (12000000 / SAMPLE_RATE)

#define MODULE_ID           (0x13)                                                  // The stereo module's ID byte.
#define STS_IBF             (0x02)                                                  // The status : input buffer full,
#define STS_F1              (0x08)                                                  // and the last byte was a command.
#define IBF_TICKS           (9 * TICKS_PER_CSP)                                     // How long it is full.

#define QUEUE_SIZE          (4096)                                                  // Samples (a power of 2) : 85ms.
#define QUEUE_START         (2000)                                                  // 42ms, before it starts playing.
#define QUEUE_LOW           (1600)                                                  // After a frame's 800 have gone in : below
#define QUEUE_HIGH          (2400)                                                  // or above these, it is put right
#define ADJUST_EVERY        (256)                                                   // a sample in every 256.

#define CSPS                (2)                                                     // The main board's, the module's.

typedef struct _AudioCSP {
    CSP csp;
    uint64_t full;                                                                  // When its input buffer empties.
    bool command;                                                                   // The last byte was a command.
    int level;                                                                      // Its output in this pass of its loop,
    int left;                                                                       // and the ticks left of that.
    int32_t total;                                                                  // The sample's so far : level x ticks.
    int32_t centre;                                                                 // The output's average (x 4096), which
} AUDIOCSP;                                                                         // is taken off.

static AUDIOCSP chips[CSPS];
static uint64_t madeTo;                                                             // The sound is made up to this tick,
static int sampleLeft;                                                              // and this much is left of the sample.
static bool stereo;                                                                 // The module has been used.

static int16_t queue[QUEUE_SIZE][2];                                                // The samples, left and right.
static uint32_t queueIn,queueOut;                                                   // Counts : in is the machine's, out the
static int adjust;                                                                  // sound task's. (adjust : see _AUDQueue.)
static int sinceAdjust;

// *******************************************************************************************
//
//                              -wav : the sound in a file
//
// *******************************************************************************************

#ifdef RUNTIME
static FILE *wave = NULL;
static uint32_t waveSamples;

/**
 * @brief      Write the WAV file's header (first with no length, at the end with it).
 */
static void _AUDWaveHeader(void) {
    uint32_t bytes = waveSamples * 4,rate = SAMPLE_RATE,byteRate = SAMPLE_RATE * 4,riff = bytes + 36,size = 16;
    uint16_t pcm = 1,channels = 2,align = 4,bits = 16;
    fseek(wave,0,SEEK_SET);
    fwrite("RIFF",1,4,wave);fwrite(&riff,4,1,wave);fwrite("WAVEfmt ",1,8,wave);fwrite(&size,4,1,wave);
    fwrite(&pcm,2,1,wave);fwrite(&channels,2,1,wave);fwrite(&rate,4,1,wave);fwrite(&byteRate,4,1,wave);
    fwrite(&align,2,1,wave);fwrite(&bits,2,1,wave);fwrite("data",1,4,wave);fwrite(&bytes,4,1,wave);
}

/**
 * @brief      Finish the file, as the emulator closes.
 */
static void _AUDWaveClose(void) {
    if (wave == NULL) return;
    _AUDWaveHeader();
    fclose(wave);
    wave = NULL;
}
#endif

/**
 * @brief      Record all the sound from now in a WAV file (16 bit stereo, 48kHz ; the PC
 *             only). It is the machine's own time, whatever speed it is run at.
 *
 * @param[in]  file  The file
 */
void MCHRecordSound(const char *file) {
    #ifdef RUNTIME
    wave = fopen(file,"wb");
    if (wave == NULL) {
        LOG("Can't write %s",file);
        return;
    }
    waveSamples = 0;
    _AUDWaveHeader();
    atexit(_AUDWaveClose);
    #else
    (void)file;
    #endif
}

// *******************************************************************************************
//
//                                      The queue
//
// *******************************************************************************************

/**
 * @brief      The sound output wants samples (its task, or SDL's thread).
 *
 * @param      out     Pairs of samples, left then right
 * @param[in]  frames  How many pairs
 */
static void _AUDSource(int16_t *out,int frames) {
    static bool playing = false;
    static int16_t left = 0,right = 0;                                              // The last played.
    for (int i = 0;i < frames;i++) {
        uint32_t waiting = __atomic_load_n(&queueIn,__ATOMIC_ACQUIRE) - queueOut;
        if (waiting == 0) playing = false;                                          // Run dry (or the machine is stopped) :
        if (waiting >= QUEUE_START) playing = true;                                 // let it fill again.
        if (playing) {
            left = queue[queueOut % QUEUE_SIZE][0];
            right = queue[queueOut % QUEUE_SIZE][1];
            __atomic_store_n(&queueOut,queueOut + 1,__ATOMIC_RELEASE);
        } else {
            left -= left / 64;right -= right / 64;                                  // Meanwhile, fade, not click.
        }
        out[i*2] = left;out[i*2+1] = right;
    }
}

/**
 * @brief      A sample for the output : lost if the queue is full (running flat out).
 */
static void _AUDQueue(int16_t left,int16_t right) {
    #ifdef RUNTIME
    if (wave != NULL) {
        int16_t pair[2] = { left,right };
        fwrite(pair,sizeof(pair),1,wave);
        waveSamples++;
    }
    #endif
    int copies = 1;
    if (++sinceAdjust >= ADJUST_EVERY) {                                            // Time for one more, or less, if it
        sinceAdjust = 0;                                                            // needs it.
        copies += adjust;
    }
    while (copies-- > 0) {
        if (queueIn - __atomic_load_n(&queueOut,__ATOMIC_ACQUIRE) >= QUEUE_SIZE) return;
        queue[queueIn % QUEUE_SIZE][0] = left;
        queue[queueIn % QUEUE_SIZE][1] = right;
        __atomic_store_n(&queueIn,queueIn + 1,__ATOMIC_RELEASE);
    }
}

// *******************************************************************************************
//
//                                      Making the sound
//
// *******************************************************************************************

/**
 * @brief      A CSP's sample, its ticks all in : with its average taken off, as the
 *             capacitors in the output do (a DAC left off centre is silent, not a level).
 */
static int _AUDSample(AUDIOCSP *a) {
    int s = a->total / TICKS_PER_SAMPLE;
    a->total = 0;
    a->centre += s - (a->centre >> 12);                                             // (About 2Hz.)
    s -= a->centre >> 12;
    return (s > 32767) ? 32767 : (s < -32768 ? -32768 : s);
}

/**
 * @brief      Make the sound up to the 80186's present.
 */
static void _AUDSync(void) {
    uint64_t now = MCHCyclesNow() * TICKS_PER_CPU;
    while (madeTo < now) {
        int run = sampleLeft;                                                       // Till the next thing : the sample's
        if ((uint64_t)run > now - madeTo) run = (int)(now - madeTo);                // end, the present, or either CSP's
        for (int i = 0;i < CSPS;i++) {                                              // next pass of its loop.
            AUDIOCSP *a = &chips[i];
            if (a->left == 0) {
                if (CSPIsIdle(&a->csp,&a->level)) a->left = run;                    // (Nothing can change it but a write,
                else a->left = CSPStep(&a->csp,&a->level) * TICKS_PER_CSP;          // so no need to run its loop.)
            }
            if (run > a->left) run = a->left;
        }
        for (int i = 0;i < CSPS;i++) {
            chips[i].total += chips[i].level * run;
            chips[i].left -= run;
        }
        madeTo += run;
        sampleLeft -= run;
        if (sampleLeft == 0) {
            sampleLeft = TICKS_PER_SAMPLE;
            int left = _AUDSample(&chips[0]),right = _AUDSample(&chips[1]);
            _AUDQueue((int16_t)left,(int16_t)(stereo ? right : left));
        }
    }
}

/**
 * @brief      The end of a frame : its sound made, and the queue looked at.
 */
void AUDEndOfFrame(void) {
    _AUDSync();
    uint32_t waiting = queueIn - __atomic_load_n(&queueOut,__ATOMIC_ACQUIRE);
    adjust = (waiting < QUEUE_LOW) ? 1 : (waiting > QUEUE_HIGH ? -1 : 0);
}

/**
 * @brief      Start : the sound output, playing from the queue.
 */
void AUDInitialise(void) {
    SNDInitialise();
    if (SNDGetSampleFrequency() != SAMPLE_RATE) LOG("Sound : the output isn't %dHz",SAMPLE_RATE);
    SNDSetSource(_AUDSource);
}

/**
 * @brief      As the machine resets.
 */
void AUDReset(void) {
    for (int i = 0;i < CSPS;i++) {
        memset(&chips[i],0,sizeof(AUDIOCSP));
        CSPReset(&chips[i].csp);
    }
    stereo = false;
    madeTo = MCHCyclesNow() * TICKS_PER_CPU;
    sampleLeft = TICKS_PER_SAMPLE;
}

// *******************************************************************************************
//
//                                      The bus
//
// *******************************************************************************************

/**
 * @brief      The 80186 reads a CSP : its status, or its data (which is never any).
 *
 * @param      a     The CSP
 * @param[in]  port  The port : bit 1 set is the status ; an odd one, nothing
 */
static uint8_t _AUDHostRead(AUDIOCSP *a,uint16_t port) {
    if ((port & 1) != 0) return 0xFF;
    if ((port & 2) == 0) return 0x00;
    return (a->command ? STS_F1 : 0) | (MCHCyclesNow() * TICKS_PER_CPU < a->full ? STS_IBF : 0);
}

/**
 * @brief      The 80186 writes to a CSP. (It is taken at once : the 9 cycles are only for
 *             the status, so a program that doesn't wait loses nothing.)
 */
static void _AUDHostWrite(AUDIOCSP *a,uint16_t port,uint8_t data) {
    if ((port & 1) != 0) return;
    _AUDSync();                                                                     // The sound before it, first.
    a->command = (port & 2) != 0;
    a->full = MCHCyclesNow() * TICKS_PER_CPU + IBF_TICKS;
    CSPWrite(&a->csp,a->command,data);
}

/**
 * @brief      82A0-82A3 : the main board's CSP.
 */
uint8_t AUDRead(uint16_t port) {
    return _AUDHostRead(&chips[0],port);
}

void AUDWrite(uint16_t port,uint8_t data) {
    _AUDHostWrite(&chips[0],port,data);
}

/**
 * @brief      8080-81FF : the module bays. The stereo module is in the first (its ports
 *             repeat through the bay's 64), and the RS-232 one (rs232.c) in the second ;
 *             the others are empty, FF.
 */
uint8_t AUDModuleRead(uint16_t port) {
    if (port >= 0x80C0 && port < 0x8100) return !SUPModuleIDMode() ? RS2Read(port) : (port & 1) ? 0xFF : RS2ReadID();
    if (port >= 0x80C0) return 0xFF;
    if (SUPModuleIDMode()) return (port & 1) ? 0xFF : MODULE_ID;
    return _AUDHostRead(&chips[1],port);
}

void AUDModuleWrite(uint16_t port,uint8_t data) {
    if (port >= 0x80C0 && port < 0x8100 && !SUPModuleIDMode()) RS2Write(port,data);
    if (port >= 0x80C0 || SUPModuleIDMode()) return;                                // (The BIOS writes FF to each bay
    _AUDHostWrite(&chips[1],port,data);                                             // before it reads its ID.)
    if (chips[1].csp.mode != 0 || chips[1].csp.ram[0x50] != 0) stereo = true;
}
