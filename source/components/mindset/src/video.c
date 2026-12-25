// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      video.c
//      Purpose :   The Mindset : the display processor. Its registers (8320, 8322), its
//                  timing (INT1, INT2), and drawing video RAM a line at a time into the
//                  display's frame buffer.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The registers are those of documents/hardware.md ("The Display Processor"), which
//      come from MAME's driver : the control register at 8322, and a data register at 8320
//      that reaches the register the control register's bits 3-0 (writes) or 6-4 (reads)
//      choose. Both are 16 bits wide.
//
//      A field is 262 lines (NTSC, 60 a second) :
//
//          0-199       The picture : picture line n is drawn as the raster passes it
//                      (so a palette change part way down shows part way down)
//          200-221     Bottom border
//          222-241     Vertical blank : INT1 is high
//          242-261     Top border
//
//      INT2 is high for the picture line the interrupt position (register 2) gives. The
//      screen position (register 0) moves the picture in the raster : it is kept but not
//      shown (the frame buffer has room for the picture only, or the picture and a fixed
//      border). Which lines are vertical blank, and where the border is, are not known
//      exactly (documents/hardware.md, Unknowns).
//
//      Video RAM is read as big endian words (the byte the 80186 writes at an even address
//      is the high byte), pixels from the top bit of each word. The modes (control bits) :
//
//          bit 14      Frame buffer : the first, or the second (16000 bytes on)
//          bit 13      IBM (CGA) layout : even lines at 0, odd lines at 2000h, 80 bytes each
//          bit 11      400 lines, interlaced : each field draws every other line, the
//                      even field the even lines
//          bits 10-9   Pixels a byte, as a power of 2 (MAME) : so bits a pixel are, 320
//                      across, 0 4, 1 2, 2 1 ; 640 across, 0 2, 1 1. A native line is
//                      160 bytes shifted right by it. (The IBM layout is 2 bits 320
//                      across, 1 bit 640 across, whatever these say.)
//          bit 8       320 pixels across (else 640)
//
//      The palette entries each pixel value uses (MAME) : 4 bits all 16 ; 2 bits 0 1 4 5
//      (320 across) or 0 4 8 12 (640 across) ; 1 bit 0 1 (native, 320 across) or 0 4.
//
//      Only lines that have changed are drawn : each line's video RAM bytes are kept, with
//      a stamp of the mode, palette and field they were drawn with, and a line whose bytes
//      and stamp are as they were is left as it is in the frame buffer. (Drawing every
//      line of every frame is more than the board can do.)
//
//      On the board the drawing is done by the second core (COMStartWorker) : the line's
//      bytes and colours are copied into a queue, so it doesn't matter that the 80186 goes on
//      and changes them. This core is left with comparing the lines. The worker can draw
//      about 120 lines a frame ; when more change (a whole new picture) the queue fills, and
//      the rest wait for the next frame, rather than slowing the Mindset down.
//
//      On the display : the picture fills the frame buffer's width (640 pixels once on the
//      PC, twice on the board's 1280 ; 320 pixels twice as wide). A 200 line picture line
//      is 2 rows on the PC (400) and 3 on the board (600, with 60 rows above and below,
//      left black : not the Mindset's border colour) ; in the 400 line modes each line is half that (on the board, 2 and 1 rows
//      alternately).
//
// *******************************************************************************************
// *******************************************************************************************

#include "mindset_module_local.h"
#include "display_module.h"
#ifdef CPU_DEBUGGER
#include "cpu_debugger.h"
#endif

#define PICTURE_LINES       (200)                                                   // Lines of a field with picture
#define VBLANK_FIRST        (222)                                                   // INT1 from here,
#define VBLANK_LAST         (241)                                                   // to here.
//
//      The display's geometry.
//
#define ROWS_PER_LINE       (DSP_HEIGHT >= 600 ? 3 : DSP_HEIGHT / PICTURE_LINES)    // Rows a 200 line picture line
#define PICTURE_HEIGHT      (PICTURE_LINES * ROWS_PER_LINE)
#define PICTURE_TOP         ((DSP_HEIGHT - PICTURE_HEIGHT) / 2)                     // Border rows above (0 on the PC)
#define PIXEL_WIDTH         (DSP_WIDTH / 640)                                       // Display pixels a 640 mode pixel

#define BIOS_DEVICE         (0x00415)                                               // The BIOS's display settings (a word at
#define BIOS_DEVICE_TV      (0x40)                                                  // 0040:0015) : bit 14, a television.

#define CONTROL_BANK        (0x4000)
#define CONTROL_IBM         (0x2000)
#define CONTROL_INTERLACE   (0x0800)
#define CONTROL_LARGE       (0x0100)

static uint8_t *vram;                                                               // Video RAM (machine.c's)
static uint16_t control;                                                            // 8322
static uint16_t screenPosition;                                                     // Register 0
static uint16_t interruptPosition;                                                  // Register 2,
static uint16_t interruptAddress;                                                   // the video RAM it is at,
static int interruptLine;                                                           // and its picture line (-1 none).
static uint8_t paletteIndex;                                                        // Register 1 : the border, and where
                                                                                    // register 4 writes the palette.
static uint8_t borderIndex;                                                         // The border's entry (not drawn)
static uint16_t paletteRaw[16];                                                     // As written (9 bits and genlock),
static uint8_t paletteBytes[16][3];                                                 // and as the frame buffer's bytes.
static int field;                                                                   // 0 even, 1 odd (interlaced modes)
static int borderDrawn = -1;                                                        // The black rows drawn (0), or not (-1)
#define SHADOW_LINES        (400)                                                   // Video RAM lines (400 interlaced)
#define SHADOW_BYTES        (160)                                                   // Bytes a line, at most
#define QUEUE_LINES         (128)                                                   // Lines that can be waiting to be drawn,
                                                                                    // a power of 2.
#define WAKE_LINES          (16)                                                    // The worker is woken every so many.

//
//      A line to draw, with all that is needed to : the 80186 goes on changing the video RAM
//      and the palette while it waits.
//
typedef struct {
    uint8_t bytes[SHADOW_BYTES];                                                    // Its video RAM,
    uint8_t palette[16][3];                                                         // the colours, as paletteBytes,
    const uint8_t *map;                                                             // the entry for each pixel value,
    uint16_t pixels;                                                                // pixels across,
    uint16_t y;                                                                     // the display row it goes to,
    uint8_t rows;                                                                   // how many rows it fills,
    uint8_t bits;                                                                   // and bits a pixel.
} DRAWLINE;

static DRAWLINE *queue;                                                             // The lines waiting : a ring, put in by
static volatile uint32_t queueIn = 0,queueOut = 0;                                  // core 0, taken out by the worker.
static bool hasWorker;                                                              // false : drawn at once, here.
static int resumeAt = -1;                                                           // The queue was full at this line of a
static bool restSkipped = false;                                                    // picture ; the rest of that one is left.
static int unwoken;                                                                 // Put in since the worker was woken.
static uint8_t *shadow;                                                             // Each line's bytes when last drawn,
static uint32_t shadowStamp[SHADOW_LINES];                                          // and the stamp it was drawn with.
static uint32_t stamp = 1;                                                          // Changed with the mode or palette.

/**
 * @brief      A word swapped end for end.
 */
static inline uint16_t _VIDSwap(uint16_t w) {
    return (uint16_t)((w >> 8) | (w << 8));
}

// *******************************************************************************************
//
//                                      Registers
//
// *******************************************************************************************

/**
 * @brief      Bits a pixel in a mode (control bits 13, 10-9, 8).
 */
static int _VIDBits(uint16_t mode) {
    bool large = (mode & CONTROL_LARGE) != 0;
    if (mode & CONTROL_IBM) return large ? 2 : 1;
    int code = (mode >> 9) & 3;
    if (code == 3) code = 2;                                                        // (Not known : as 2.)
    int bits = (large ? 4 : 2) >> code;
    return bits ? bits : 1;                                                         // (640 across, code 2 : as 1.)
}

/**
 * @brief      The video RAM address and picture line of the interrupt position, from
 *             register 2 and the mode (MAME's reckoning) : x in bits 15-8, y in 7-0, both
 *             counted back from the bottom right.
 */
static void _VIDInterruptPosition(void) {
    int x = (159 - ((interruptPosition >> 8) & 0xFF)) * ((control & CONTROL_LARGE) ? 2 : 4);
    int y = 199 - (interruptPosition & 0xFF);
    int bppCode = (control >> 9) & 3;
    int large = (control & CONTROL_LARGE) ? 1 : 0;
    int address;
    if (control & CONTROL_IBM) {
        address = (y & 1) * 0x2000 + (y >> 1) * 80 + (x >> (3 - large));
    } else {
        static const int stride[4] = { 160,80,40,40 };
        address = y * stride[bppCode] + (x >> (bppCode - large + 2));
    }
    if (control & CONTROL_BANK) address += 16000;
    interruptAddress = (uint16_t)(address & 0x7FFF);
    interruptLine = (y >= 0 && y < PICTURE_LINES) ? y : -1;
}

/**
 * @brief      A palette entry written (register 4) : the word is byte swapped (MAME), then
 *             for a television, 3 bits each of red (0-2), green (3-5) and blue (6-8), and
 *             genlock (9).
 *
 *             An RGB monitor has only 16 colours, from the low four bits : blue (0), green
 *             (1), red (2) and intensity (3). Programs give both in one word, the monitor's
 *             at the top, and the BIOS moves those down when it is set to a monitor
 *             (F800:53D8). So the word doesn't say which it is for : the display "plugged
 *             in" here is the one the BIOS is set to (the SYS CONFIG screen's TV / Monitor).
 */
static void _VIDSetPalette(int index,uint16_t data) {
    data = _VIDSwap(data);
    paletteRaw[index] = data;
    uint8_t *c = paletteBytes[index];                                               // The frame buffer is blue, green, red.
    if ((MCHPeek(BIOS_DEVICE + 1) & BIOS_DEVICE_TV) == 0) {                         // A monitor :
        uint8_t on = (data & 8) ? 0xFF : 0xAA;                                      // on is AA, or FF if intense, and off is
        uint8_t off = ((data & 15) == 8) ? 0x55 : 0;                                // 0 : a video of one has a pure blue sky,
        for (int i = 0;i < 3;i++) c[i] = ((data >> i) & 1) ? on : off;              // not IBM's 5555FF. (Intense black : grey,
                                                                                    // a guess.)
    } else {                                                                        // A television.
        c[0] = (uint8_t)(((data >> 6) & 7) * 255 / 7);
        c[1] = (uint8_t)(((data >> 3) & 7) * 255 / 7);
        c[2] = (uint8_t)((data & 7) * 255 / 7);
    }
    stamp++;                                                                        // Every line, again.
}

/**
 * @brief      The 80186 reads 8320 (the register control bits 6-4 choose) or 8322.
 */
uint16_t VIDRead(uint16_t port) {
    if ((port & 2) != 0) return control;
    switch ((control >> 4) & 7) {
        case 1: {                                                                   // Video RAM at the interrupt position
            uint16_t v = vram[interruptAddress & 0x7FFE] | (vram[(interruptAddress | 1) & 0x7FFF] << 8);
            if (interruptAddress & 1) v >>= 8;
            return _VIDSwap((uint16_t)(v << 4));
        }
        case 5:                                                                     // Status : bit 7 set (MAME ; what it
            return 0x0080;                                                          // is, is unknown).
    }
    return 0;
}

/**
 * @brief      The 80186 writes 8320 (the register control bits 3-0 choose) or 8322.
 */
void VIDWrite(uint16_t port,uint16_t data) {
    if ((port & 2) != 0) {
        if ((control ^ data) & 0xFF00) {                                            // A new mode (or frame buffer).
            LOG("Display : %s, %d x %d, %d bits a pixel, frame buffer %d (%04X)",
                (data & CONTROL_IBM) ? "IBM layout" : "native",(data & CONTROL_LARGE) ? 320 : 640,
                (data & CONTROL_INTERLACE) ? 400 : 200,_VIDBits(data),(data & CONTROL_BANK) ? 2 : 1,data);
            stamp++;
        }
        control = data;
        _VIDInterruptPosition();
        return;
    }
    switch (control & 0x0F) {
        case 0: screenPosition = data;break;                                        // Screen position
        case 1:                                                                     // Border, and the palette's index
            paletteIndex = borderIndex = (data >> 8) & 0x0F;
            break;
        case 2: interruptPosition = data;_VIDInterruptPosition();break;             // Interrupt position
        case 4:                                                                     // A palette entry, then the next
            _VIDSetPalette(paletteIndex,data);
            paletteIndex = (paletteIndex + 1) & 0x0F;
            break;
        case 5: break;                                                              // Genlock : no external video.
    }
}

// *******************************************************************************************
//
//                                          Drawing
//
// *******************************************************************************************

/**
 * @brief      Fill rows of the frame buffer with black (the rows above and below the
 *             picture on the board).
 */
static void _VIDBorderRows(int y,int rows) {
    while (rows > 0) {
        int n = rows > 3 ? 3 : rows;                                                // (A row buffer holds 3.)
        uint8_t *row = DSPRowBuffer();
        memset(row,0,DSP_WIDTH * 3);
        DSPRowOutput(row,0,DSP_STRIDE,y,n);
        y += n;rows -= n;
    }
}

/**
 * @brief      Draw one line of video RAM into a row : its pixels, through the palette
 *             entries the mode uses, each repeated to fill the width.
 *
 * @param      row      The row (DSP_STRIDE bytes)
 * @param[in]  line     The line's bytes
 * @param[in]  bits     Bits a pixel (1, 2, 4)
 * @param[in]  pixels   Pixels across (320, 640)
 * @param[in]  map      The palette entry for each pixel value
 * @param[in]  palette  The colours
 */
static void _VIDDrawLine(uint8_t *row,const uint8_t *line,int bits,int pixels,const uint8_t *map,
                                                                        const uint8_t palette[16][3]) {
    int repeat = PIXEL_WIDTH * (640 / pixels);                                      // Display pixels a pixel
    int perWord = 16 / bits;
    int mask = (1 << bits) - 1;
    uint8_t *out = row;
    for (int w = 0;w < pixels / perWord;w++) {
        uint16_t word = (line[0] << 8) | line[1];                                   // Big endian
        line += 2;
        for (int p = 0;p < perWord;p++) {
            const uint8_t *c = palette[map[(word >> (16 - bits * (p + 1))) & mask]];
            uint8_t b = c[0],g = c[1],rd = c[2];
            switch (repeat) {                                                       // (Unrolled : the board's most
                case 4: out[9] = b;out[10] = g;out[11] = rd;                        // common widths.)
                        out[6] = b;out[7] = g;out[8] = rd;
                        // fall through
                case 2: out[3] = b;out[4] = g;out[5] = rd;
                        // fall through
                case 1: out[0] = b;out[1] = g;out[2] = rd;
                        break;
                default: for (int r = 0;r < repeat;r++) { out[r * 3] = b;out[r * 3 + 1] = g;out[r * 3 + 2] = rd; }
            }
            out += repeat * 3;
        }
    }
}

/**
 * @brief      Draw a line from the queue.
 */
static void _VIDDrawQueued(const DRAWLINE *d) {
    uint8_t *row = DSPRowBuffer();
    _VIDDrawLine(row,d->bytes,d->bits,d->pixels,d->map,d->palette);
    DSPRowOutput(row,0,DSP_STRIDE,d->y,d->rows);
}

/**
 * @brief      The worker : draw all the lines waiting. (On the board's second core : it uses
 *             nothing that the machine changes.)
 */
static void _VIDWorker(void) {
    while (queueOut != __atomic_load_n(&queueIn,__ATOMIC_ACQUIRE)) {
        _VIDDrawQueued(&queue[queueOut % QUEUE_LINES]);
        __atomic_store_n(&queueOut,queueOut + 1,__ATOMIC_RELEASE);
    }
}

/**
 * @brief      Wake the worker, if lines have been put in since it was last woken. Once a
 *             frame at least, so none is left waiting when the machine is paused.
 */
void VIDWake(void) {
    if (unwoken == 0) return;
    unwoken = 0;
    COMWakeWorker();
}

/**
 * @brief      Look at picture line n of this field, and if it has changed, have it drawn.
 */
static void _VIDDrawPictureLine(int n) {
    static const uint8_t map4[16] = { 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15 };
    static const uint8_t map2Large[4] = { 0,1,4,5 },map2Small[4] = { 0,4,8,12 };
    static const uint8_t map1Large[2] = { 0,1 },map1Small[2] = { 0,4 };
    bool large = (control & CONTROL_LARGE) != 0;
    bool ibm = (control & CONTROL_IBM) != 0;
    bool interlace = (control & CONTROL_INTERLACE) != 0 && !ibm;
    int bits = _VIDBits(control);
    int pixels = large ? 320 : 640;
    const uint8_t *map = (bits == 4) ? map4 : (bits == 2) ? (large ? map2Large : map2Small) :
                         ((large && !ibm) ? map1Large : map1Small);

    //
    //      If the queue fills (a whole new picture, as the worker can draw about 120 lines a
    //      frame), this core doesn't wait : the rest of the picture is left, and the next
    //      frame starts from there, so every part has its turn. What is left out is still
    //      different from what was last drawn, so it is drawn when it is looked at again.
    //
    if (n == 0) restSkipped = false;
    if (restSkipped || n < resumeAt) return;
    resumeAt = -1;
    if (queueIn - __atomic_load_n(&queueOut,__ATOMIC_ACQUIRE) >= QUEUE_LINES) {
        resumeAt = n;
        restSkipped = true;
        return;
    }

    int line = interlace ? n * 2 + field : n;                                       // The line of video RAM,
    uint32_t address = (control & CONTROL_BANK) ? 16000 : 0;                        // and where it is.
    if (ibm) {
        address += (line & 1) * 0x2000 + (line >> 1) * 80;
    } else {
        address += line * (pixels * bits / 8);
    }
    int y = PICTURE_TOP + n * ROWS_PER_LINE,rows = ROWS_PER_LINE;                   // Where it goes.
    if (interlace) {                                                                // Half the rows : even lines the
        int even = (ROWS_PER_LINE + 1) / 2;                                         // first (more) of them.
        if (field == 0) rows = even; else { y += even;rows = ROWS_PER_LINE - even; }
        if (rows == 0) return;
    }
    int bytes = pixels * bits / 8;                                                  // The line's bytes : as last drawn ?
    address &= 0x7FFF;                                                              // (If it goes past the end, the start follows.)
    const uint8_t *current = vram + address;
    uint8_t joined[SHADOW_BYTES];
    if (address + bytes > 0x8000) {
        for (int i = 0;i < bytes;i++) joined[i] = vram[(address + i) & 0x7FFF];
        current = joined;
    }
    uint32_t lineStamp = stamp * 2;                                                 // (Interlaced : each field its own.)
    if (control & CONTROL_INTERLACE) lineStamp += (uint32_t)field;
    uint8_t *kept = shadow + line % SHADOW_LINES * SHADOW_BYTES;
    if (shadowStamp[line % SHADOW_LINES] == lineStamp && memcmp(kept,current,bytes) == 0) return;
    shadowStamp[line % SHADOW_LINES] = lineStamp;
    memcpy(kept,current,bytes);

    DRAWLINE *d = &queue[queueIn % QUEUE_LINES];
    memcpy(d->bytes,kept,bytes);
    memcpy(d->palette,paletteBytes,sizeof(paletteBytes));
    d->map = map;d->pixels = (uint16_t)pixels;d->bits = (uint8_t)bits;
    d->y = (uint16_t)y;d->rows = (uint8_t)rows;
    __atomic_store_n(&queueIn,queueIn + 1,__ATOMIC_RELEASE);
    if (!hasWorker) {
        _VIDWorker();
    } else if (++unwoken >= WAKE_LINES) {
        VIDWake();
    }
}

// *******************************************************************************************
//
//                                      Timing
//
// *******************************************************************************************

/**
 * @brief      A scanline has been run : draw it, if it is picture, and set INT1 and INT2
 *             for the next.
 *
 * @param[in]  line  The line just run (0-261)
 * @param[in]  next  The line starting
 */
void VIDEndOfLine(int line,int next) {
    bool drawing = true;
    #ifdef CPU_DEBUGGER
    drawing = !DBGIsShowing();                                                      // Not over the debugger.
    #endif
    if (!drawing) { stamp++;borderDrawn = -1; }                                     // (Under the debugger : all again after.)
    if (drawing && line < PICTURE_LINES) _VIDDrawPictureLine(line);
    if (line == PICTURE_LINES) {                                                    // The picture done : the rows above and
        if (drawing && PICTURE_TOP > 0 && borderDrawn != 0) {                       // below, black, once. (No DSPFlush() : the rows
                                                                                    // go by DMA, past the cache, and a
                                                                                    // flush of the whole frame buffer each
                                                                                    // frame costs more than the 80186.)
            _VIDBorderRows(0,PICTURE_TOP);
            _VIDBorderRows(PICTURE_TOP + PICTURE_HEIGHT,DSP_HEIGHT - PICTURE_TOP - PICTURE_HEIGHT);
            borderDrawn = 0;
        }
    }
    if (next == 0) field ^= 1;                                                      // A new field.
    P186SetInput(1,next >= VBLANK_FIRST && next <= VBLANK_LAST);                    // INT1 : vertical blank
    P186SetInput(2,next == interruptLine);                                          // INT2 : the interrupt line
}

/**
 * @brief      Draw every line, and the rows above and below, again (the menu has been
 *             over them).
 */
void VIDRedraw(void) {
    stamp++;
    borderDrawn = -1;
}

/**
 * @brief      Start : the memory the display needs, and the board's second core to draw it.
 *             Called before anything else wants the internal RAM (the SD card takes 30K of
 *             it as it is first used), so that the queue, which both cores use on every
 *             line, is in the fast part of it, not the low power RAM.
 */
void VIDInitialise(void) {
    shadow = malloc(SHADOW_LINES * SHADOW_BYTES);
    queue = COMFastMemory(QUEUE_LINES * sizeof(DRAWLINE));
    if (shadow == NULL || queue == NULL) ERROR("No memory for the display");
    hasWorker = COMStartWorker(_VIDWorker);
    if (hasWorker) DSPSetWait(COMFinishWorker);
}

/**
 * @brief      Start : the video RAM to read, and the registers as at power on (all 0 :
 *             the first frame buffer, 640 x 200, 2 bits a pixel).
 */
void VIDReset(uint8_t *videoRAM) {
    vram = videoRAM;
    stamp++;
    control = screenPosition = interruptPosition = 0;
    paletteIndex = borderIndex = 0;
    for (int i = 0;i < 16;i++) _VIDSetPalette(i,0);
    field = 0;
    borderDrawn = -1;
    _VIDInterruptPosition();
    P186SetInput(1,false);
    P186SetInput(2,interruptLine == 0);
}
