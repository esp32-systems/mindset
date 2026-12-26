// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      run.c
//      Purpose :   Running the Mindset in real time, faster, or a few frames at a time.
//      Date :      25th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      A frame is a 60th of a second. The next is due when it should be from the first, so it doesn't drift. If
//      it is very late it starts again from now. While a disk is used (MCHDiskBusy) it runs flat out, as loading is
//      slow on a Mindset, and needs nothing in real time. While it is paused (control.py) nothing runs, but for
//      the frames RUN asked for.
//

#include "storage_module.h"
#include "mindset_module_local.h"
#include "commit.h"                                                                 // BUILD_COMMIT (made by the build)
#include "sound_module.h"

#define FRAME_US(n)     ((uint64_t)(n) * 1000000 / MCH_FRAMES_PER_SECOND)           // n frames, in microseconds
#define VERY_LATE       (10)                                                        // Frames

static int speed = 1;                                                               // Times real speed, 0 for flat out
static bool paused = false;
static uint32_t framesLeft = 0;                                                     // Paused, but run these first
static uint64_t startTime = 0;                                                      // When the first was due,
static uint64_t framesRun = 0;                                                      // and how many there have been since
static uint32_t frames = 0;                                                         // Ever
static uint64_t busy = 0;                                                           // Microseconds running it, ever

//
//      Flat out it is silent, as the sound would be too fast.
//
void MCHStartClock(void) {
    SNDMute(paused || speed == 0);
    startTime = COMClockMicroseconds();framesRun = 0;
}

void MCHSetSpeed(int times) {
    speed = (times < 0) ? 0 : (times > MCH_MAX_SPEED) ? MCH_MAX_SPEED : times;
    MCHStartClock();
}

int MCHGetSpeed(void) { return speed; }

void MCHPause(bool on) {
    paused = on;framesLeft = 0;
    MCHStartClock();
}

bool MCHIsPaused(void) { return paused; }

/**
 * @brief      Run some frames, then pause.
 */
void MCHRunFrames(uint32_t count) { MCHPause(true);framesLeft = count; }

uint32_t MCHFramesLeft(void) { return framesLeft; }
uint32_t MCHFramesRun(void) { return frames; }
uint64_t MCHTimeBusy(void) { return busy; }
const char *MCHBuildCommit(void) { return BUILD_COMMIT; }

/**
 * @brief      Run a frame if it is time for one. Call it all the time.
 *
 * @return     true if it did.
 */
bool MCHUpdate(void) {
    static bool wasFast = false;
    if (paused && framesLeft == 0) return false;
    const uint64_t now = COMClockMicroseconds();
    const bool fast = speed == 0 || MCHDiskBusy();
    if (wasFast && !fast) MCHStartClock();
    wasFast = fast;
    if (!fast) {
        const uint64_t nextTime = startTime + FRAME_US(framesRun) / speed;
        if (now < nextTime) return false;
        if (now - nextTime > FRAME_US(VERY_LATE)) MCHStartClock();
        framesRun++;
    }
    MCHRunFrame();
    if (MCHDiskBusy()) STGLoading();                                                // Flash the LED
    busy += COMClockMicroseconds() - now;
    frames++;
    if (framesLeft != 0) framesLeft--;
    return true;
}
