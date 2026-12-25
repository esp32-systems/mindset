// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      clock_module.h
//      Purpose :   The time and date : from the PC, or on the board, the network
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      On the PC (runtime/source/clock) this is the PC's own clock. The board has no clock
//      that lasts while it is off, so there the time is not known until an NTP server gives
//      it, if a network cable is plugged in, or control.py does (CLKSetTime).
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <time.h>

#include "common_module.h"

void CLKInitialise(const char *zone,const char *server);                            // Start : the time zone (as POSIX's TZ)
                                                                                    // and the NTP server (board).
bool CLKGetTime(struct tm *local);                                                  // The local time ; false if not known.
uint32_t CLKTimesSet(void);                                                         // Goes up when the time becomes known, or
                                                                                    // is set by CLKSetTime().
void CLKSetTime(uint32_t utc);                                                      // Set it : seconds since 1970, UTC.
