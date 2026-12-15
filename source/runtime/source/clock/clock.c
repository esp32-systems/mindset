// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      clock.c
//      Purpose :   The time and date on the PC : its own clock
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#include "clock_module.h"

static int64_t offset = 0;                                                          // From the PC's clock, if CLKSetTime() was
static uint32_t timesSet = 1;                                                       // used (seconds). Known from the start.

/**
 * @brief      Start. The PC knows its own time zone, and needs no server.
 */
void CLKInitialise(const char *zone,const char *server) {
    (void)zone;(void)server;
}

/**
 * @brief      The local time.
 */
bool CLKGetTime(struct tm *local) {
    time_t now = time(NULL) + (time_t)offset;
    struct tm *t = localtime(&now);
    if (t == NULL) return false;
    *local = *t;
    return true;
}

uint32_t CLKTimesSet(void) { return timesSet; }

/**
 * @brief      Set the time : only the Mindset's, not the PC's.
 */
void CLKSetTime(uint32_t utc) {
    offset = (int64_t)utc - (int64_t)time(NULL);
    timesSet++;
}
