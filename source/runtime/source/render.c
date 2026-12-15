// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      render.c
//      Purpose :   The display in the runtime : the frame buffer, shown in the window.
//      Date :      11th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#include <runtime.h>

static uint8_t *frameBuffer = NULL;                                                 // As the board's : 3 bytes a pixel,
static SDL_Surface *frameSurface = NULL;                                            // blue, green, red.

/**
 * @brief      Start the display : the frame buffer, all black.
 */
void DSPInitialise(void) {
    if (frameBuffer != NULL) return;
    frameBuffer = calloc(DSP_STRIDE * DSP_HEIGHT,1);
    frameSurface = SDL_CreateSurfaceFrom(DSP_WIDTH,DSP_HEIGHT,SDL_PIXELFORMAT_BGR24,frameBuffer,DSP_STRIDE);
}

/**
 * @return     The frame buffer : DSP_HEIGHT lines of DSP_STRIDE bytes, 3 bytes a pixel
 *             (blue, green, red).
 */
uint8_t *DSPGetFrameBuffer(void) {
    return frameBuffer;
}

/**
 * @brief      Make lines written show : the window is drawn from the frame buffer each
 *             frame, so there is nothing to do.
 *
 * @param[in]  y      First line
 * @param[in]  lines  Number of lines
 */
void DSPFlush(int y,int lines) {
}

/**
 * @return     A row to build, for DSPRowOutput() : here, always the same one.
 */
uint8_t *DSPRowBuffer(void) {
    static uint8_t row[DSP_STRIDE];
    return row;
}

/**
 * @brief      Copy a row built (from DSPRowBuffer()) to the frame buffer : here, at once.
 *
 * @param      row    The row
 * @param[in]  x      The first byte (of DSP_STRIDE) to copy
 * @param[in]  width  How many bytes
 * @param[in]  y      The first line it goes to
 * @param[in]  rows   How many lines (each the same)
 */
void DSPRowOutput(uint8_t *row,int x,int width,int y,int rows) {
    for (int r = 0;r < rows;r++) memcpy(frameBuffer + (y + r) * DSP_STRIDE + x,row + x,width);
}

/**
 * @brief      Show the frame buffer, scaled up to fit the window. Its shape is kept : as
 *             large as fits, centred, black either side (or above and below) if the
 *             window is another shape. Each pixel becomes a block of them (nearest), so
 *             they stay sharp rather than blurred.
 *
 * @param      surface  The window's surface ; NULL (headless) draws nothing.
 */
void RNDRender(SDL_Surface *surface) {
    if (surface == NULL || frameSurface == NULL) return;
    SDL_Rect target;
    if (surface->w * DSP_HEIGHT > surface->h * DSP_WIDTH) {                         // Wider than the frame : full height,
        target.h = surface->h;                                                      // and the width to match.
        target.w = surface->h * DSP_WIDTH / DSP_HEIGHT;
    } else {                                                                        // Taller (or the same) : full width,
        target.w = surface->w;                                                      // and the height to match.
        target.h = surface->w * DSP_HEIGHT / DSP_WIDTH;
    }
    target.x = (surface->w - target.w) / 2;                                         // Centred.
    target.y = (surface->h - target.h) / 2;
    SDL_FillSurfaceRect(surface,NULL,0);                                            // Black round it,
    SDL_BlitSurfaceScaled(frameSurface,NULL,surface,&target,SDL_SCALEMODE_NEAREST); // and the frame, scaled up.
}
