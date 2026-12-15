// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      display_module.h
//      Purpose :   Display : the board's HDMI output, a 1280 x 720 60Hz RGB888 frame buffer.
//      Date :      11th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once
#include <stdint.h>
#include <stdbool.h>

#include "common_module.h"

//
//      On the board, the HDMI output : 1280 x 720. On the PC (the runtime) the frame buffer
//      is the Mindset's own picture, 640 x 400 (its largest mode), and SDL scales it up to
//      the window (runtime/source/render.c), so nothing is scaled twice.
//
#ifdef RUNTIME
#define DSP_WIDTH           (640)                                                   // Pixels across
#define DSP_HEIGHT          (400)                                                   // Lines down
#else
#define DSP_WIDTH           (1280)                                                  // Pixels across
#define DSP_HEIGHT          (720)                                                   // Lines down
#endif
#define DSP_BYTES_PER_PIXEL (3)                                                     // RGB888 : blue, green, red in memory.
#define DSP_STRIDE          (DSP_WIDTH * DSP_BYTES_PER_PIXEL)                       // Bytes from one line to the next.

APIX void DSPInitialise(void);                                                      // Start the display, all black.
APIX uint8_t *DSPGetFrameBuffer(void);                                              // The frame buffer, which is shown.
APIX void DSPFlush(int y,int lines);                                                // Make lines written show (cache).
APIX uint8_t *DSPRowBuffer(void);                                                   // A row to build (DSP_STRIDE bytes),
APIX void DSPRowOutput(uint8_t *row,int x,int width,int y,int rows);                // then out : bytes x.. of rows y..
APIX void DSPSetPixel(int x,int y,uint32_t rgb);                                    // Write one pixel, $RRGGBB (not flushed).
APIX void DSPFillRect(int x,int y,int w,int h,uint32_t rgb);                        // Fill a rectangle (not flushed).
