// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      platform.c
//      (Adapted from the c65-emulator's 4510 debugger.)
//      Purpose :   80186 debugger : the screen and sound, on the board and in the runtime.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The grid is drawn on the display's frame buffer (display_module.h), which both the
//      board and the runtime have : as large as fits (three times on the board, once on
//      the PC, whose window SDL scales up), in the middle. What was
//      there is kept when it is first shown, and put back when it goes, so the display is
//      as the application left it. Only the cells that change are drawn.
//

#include <stdlib.h>
#include <string.h>
#include "common_module.h"
#include "display_module.h"
#include "sound_module.h"
#include "cpu80186.h"
#include "cpu_debugger.h"
#include "debugger_local.h"

#define SCALE_X         (DSP_WIDTH / (GRID_WIDTH * CELL_WIDTH))                     // As large as fits.
#define SCALE_Y         (DSP_HEIGHT / (GRID_HEIGHT * CELL_HEIGHT))
#define SCALE           (SCALE_X < SCALE_Y ? SCALE_X : SCALE_Y)
#define AREA_WIDTH      (GRID_WIDTH * CELL_WIDTH * SCALE)                           // The grid, on the display.
#define AREA_HEIGHT     (GRID_HEIGHT * CELL_HEIGHT * SCALE)
#define X_ORIGIN        ((DSP_WIDTH - AREA_WIDTH) / 2)
#define Y_ORIGIN        ((DSP_HEIGHT - AREA_HEIGHT) / 2)

static bool onDisplay = false;                                                      // The grid is drawn on the display.
static uint8_t *saved = NULL;                                                       // What was under it.
static DBGCELL painted[GRID_HEIGHT][GRID_WIDTH];                                    // What is drawn there.
static uint8_t colourBytes[5][3];                                                   // Colours, as the frame buffer's bytes.

/**
 * @brief      Set up the colours.
 */
void DBGPlatformStart(void) {
    for (int i = 0;i < 5;i++) {                                                     // 0xRGB -> blue, green, red bytes.
        int c = dbgColours[i];
        colourBytes[i][0] = (c & 15) * 17;
        colourBytes[i][1] = ((c >> 4) & 15) * 17;
        colourBytes[i][2] = ((c >> 8) & 15) * 17;
    }
}

/**
 * @brief      Sound on (running) or off (stopped) : the sound stops with the CPU.
 */
void DBGPlatformSound(bool on) {
    SNDMute(!on);
}

/**
 * @brief      Fill a rectangle of the frame buffer with a colour.
 */
static void Fill(uint8_t *fb,int x,int y,int w,int h,int colour) {
    const uint8_t *c = colourBytes[colour];
    for (int j = 0;j < h;j++) {
        uint8_t *p = fb + (y + j) * DSP_STRIDE + x * DSP_BYTES_PER_PIXEL;
        for (int i = 0;i < w;i++) {
            *p++ = c[0];*p++ = c[1];*p++ = c[2];
        }
    }
}

/**
 * @brief      Draw a row of the grid on the frame buffer.
 */
static void DrawRow(uint8_t *fb,int row) {
    int y = Y_ORIGIN + row * CELL_HEIGHT * SCALE;
    Fill(fb,X_ORIGIN,y,AREA_WIDTH,CELL_HEIGHT * SCALE,DBG_BACKGROUND);
    for (int col = 0;col < GRID_WIDTH;col++) {
        DBGCELL *cell = &dbgGrid[row][col];
        int x = X_ORIGIN + col * CELL_WIDTH * SCALE;
        if ((cell->colours & 15) != DBG_BACKGROUND) Fill(fb,x,y,CELL_WIDTH * SCALE,CELL_HEIGHT * SCALE,cell->colours & 15);
        const uint8_t *glyph = debuggerFont + (cell->character - 0x20) * 5;
        for (int column = 0;column < 5;column++) {                                  // Each column, runs of set pixels.
            uint8_t bits = glyph[column];
            for (int line = 0;line < 7;) {
                if ((bits & (1 << line)) == 0) { line++;continue; }
                int start = line;
                while (line < 7 && (bits & (1 << line)) != 0) line++;
                Fill(fb,x + column * SCALE,y + start * SCALE,SCALE,(line - start) * SCALE,cell->colours >> 4);
            }
        }
    }
}

/**
 * @brief      Copy the area the grid covers between the frame buffer and the saved copy.
 *
 * @param[in]  save  true to save it, false to put it back.
 */
static void SaveRestore(uint8_t *fb,bool save) {
    if (saved == NULL) saved = malloc(AREA_WIDTH * AREA_HEIGHT * DSP_BYTES_PER_PIXEL);
    if (saved == NULL) return;
    for (int y = 0;y < AREA_HEIGHT;y++) {
        uint8_t *screen = fb + (Y_ORIGIN + y) * DSP_STRIDE + X_ORIGIN * DSP_BYTES_PER_PIXEL;
        uint8_t *copy = saved + y * AREA_WIDTH * DSP_BYTES_PER_PIXEL;
        if (save) memcpy(copy,screen,AREA_WIDTH * DSP_BYTES_PER_PIXEL);
        else memcpy(screen,copy,AREA_WIDTH * DSP_BYTES_PER_PIXEL);
    }
}

/**
 * @brief      Show the grid on the display if the debugger is showing (drawing the rows
 *             that have changed), or put back what was there if it is not.
 */
void DBGPlatformShow(void) {
    uint8_t *fb = DSPGetFrameBuffer();
    if (fb == NULL) return;
    if (!dbg.showing) {                                                             // Gone : what was there, back.
        if (onDisplay) {
            SaveRestore(fb,false);
            DSPFlush(Y_ORIGIN,AREA_HEIGHT);
            onDisplay = false;
        }
        return;
    }
    bool all = !onDisplay;
    if (all) {                                                                      // Newly shown : keep what is under it.
        SaveRestore(fb,true);
        onDisplay = true;
    }
    int first = -1,last = -1;
    for (int row = 0;row < GRID_HEIGHT;row++) {
        bool changed = all || memcmp(painted[row],dbgGrid[row],sizeof(painted[row])) != 0;
        if (changed) {
            DrawRow(fb,row);
            memcpy(painted[row],dbgGrid[row],sizeof(painted[row]));
            if (first < 0) first = row;
            last = row;
        }
    }
    if (first >= 0) {
        DSPFlush(Y_ORIGIN + first * CELL_HEIGHT * SCALE,(last - first + 1) * CELL_HEIGHT * SCALE);
    }
}
