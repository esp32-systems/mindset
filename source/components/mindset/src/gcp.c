// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      gcp.c
//      Purpose :   The graphics coprocessor (GCP) : the Mindset's blitter
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk)
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The 80186 puts a parameter block in memory, its address in the command area in video
//      RAM (BFD78 offset, BFD7A segment), a global mode at BFD76, and writes anything to port
//      8300. The GCP does the transfer and sets bits 8 and 9 of the status word at BFD74
//      (the BIOS waits for bit 9), and bit 10 if it found a collision. All the GCP's words are big endian : the first byte is the high
//      one. See documents/hardware.md for the block and the mode bits.
//
//      Here the words are all moved at once, when 8300 is written, but the GCP is then busy
//      for as long as it would have taken : the status, the interrupt and the 80186's TEST
//      pin (which the BIOS waits on with WAIT, so it must be the GCP's busy line) come at the
//      end of that. The 80186 runs on meanwhile.
//
//      How long is an estimate : the words read and written, times CYCLES_PER_ACCESS. That
//      was chosen so that Vyper's opening has the frame rate it has in a video of a real
//      Mindset, to about 1 part in 8 at the worst (documents/hardware.md).
//
//      How a transfer is thought of here (the normal, bit by bit, case) : the source and
//      the destination are each a stream of bits, read from the top bit of each word down
//      and word after word. A bit's place in a word is given as 15 (the top) to 0. The first
//      pixel of the destination is at bit `dstBit` of the first word, the first of the source
//      at bit `srcBit`. So each destination word k (k = 0, 1 ...) takes the 16 source bits
//      starting `k * 16 + (dstBit - srcBit)` bits into the source stream ; where that is
//      before the source's first word, the bits are 0 (they are outside the width anyway).
//      Then :
//
//          source bits AND'd with the source mask,
//          combined with the destination by the logic operation,
//          written where the write mask allows : inside the width, where the (rotated)
//          destination write mask has 1s, and (when transparent) where the source pixel
//          isn't 0.
//
//      Each line starts again at its own addresses (each plus its step from the line
//      before). Without "advance the source", the source is the same word all along, and
//      the same for every line.
//
//      Right to left and collision detection are worked out from the BIOS (see their
//      functions) ; MAME leaves them out. Clipping is the BIOS's own work (F800:42E0),
//      not the GCP's. The interrupt is worked out from the BIOS too (GCPWrite).
//
// *******************************************************************************************
// *******************************************************************************************

#include "mindset_module_local.h"

#define COMMAND_STATUS      (0xBFD74)                                               // The command area : status,
#define COMMAND_MODE        (0xBFD76)                                               // the global mode,
#define COMMAND_OFFSET      (0xBFD78)                                               // and the parameter block's address.
#define COMMAND_SEGMENT     (0xBFD7A)

#define STATUS_DONE         (0x03)                                                  // Bits 8 and 9 (the status word's high
                                                                                    // byte, BFD75) : finished. (The BIOS
                                                                                    // sets 0300 as idle, F800:5A9A.)
#define STATUS_COLLISION    (0x04)                                                  // Bit 10 : a collision was found.

#define GLOBAL_INTERRUPT    (0x0002)                                                // Global mode bit 1 : interrupt when
                                                                                    // done (the BIOS's SET COLLISION/CLIP/
                                                                                    // DONE DETECT toggles it, F800:3E07).
#define SETUP_ACCESSES      (20)                                                    // To start : the command area, the 14
                                                                                    // words of the block, and the status.
#define CYCLES_PER_ACCESS   (10)                                                    // 80186 cycles a word read or written.

#define PORT_START          (0x8300)
#define PORT_CLEAR          (0x8340)                                                // Clears the interrupt (F800:1534).

#define MODE_FAST           (0x4000)                                                // The parameter block's mode bits.
#define MODE_PIXEL_SHIFT    (11)                                                    // Pixel width : 1 << this field.
#define MODE_INVERT_HIT     (0x0400)
#define MODE_PATTERN        (0x0200)
#define MODE_ADVANCE        (0x0100)
#define MODE_COLLIDE        (0x0080)
#define MODE_TRANSPARENT    (0x0040)
#define MODE_RIGHT_TO_LEFT  (0x0020)
#define MODE_LOGIC_SHIFT    (2)                                                     // The logic operation (3 bits).

typedef struct _GCPBlock {                                                          // The parameter block, as read.
    uint16_t mode;
    uint16_t srcAddress,srcBit;                                                     // Bit : 15 (top) to 0.
    uint16_t dstAddress,dstBit;
    uint16_t width,height;                                                          // Width in bits, height in lines.
    uint16_t srcStep,dstStep;                                                       // Bytes from one line to the next.
    uint16_t srcMask;                                                               // AND'd with the source.
    uint16_t srcSegment,dstSegment;
    uint16_t writeMask;                                                             // Destination bits that may change.
    uint16_t collision;                                                             // Collision mask and value (not yet).
} GCPBLOCK;

static uint32_t started;                                                            // Transfers started, for the log.
static uint32_t unknownModes;                                                       // Global modes not known, logged.

static bool running;                                                                // A transfer is going on,
static uint64_t doneAt;                                                             // until this 80186 cycle : then
static uint8_t doneStatus;                                                          // these bits go in the status,
static bool doneInterrupt;                                                          // and it interrupts.

// *******************************************************************************************
//
//                                  Memory, in big endian words
//
// *******************************************************************************************

/**
 * @brief      The 20 bit address of segment:offset. The offset wraps in the segment.
 */
static inline uint32_t _GCPAddress(uint16_t segment,uint16_t offset) {
    return (((uint32_t)segment << 4) + offset) & 0xFFFFF;
}

/**
 * @brief      Read a big endian word at segment:offset.
 */
static inline uint16_t _GCPRead(uint16_t segment,uint16_t offset) {
    return (uint16_t)((MCHPeek(_GCPAddress(segment,offset)) << 8) | MCHPeek(_GCPAddress(segment,offset + 1)));
}

/**
 * @brief      Write a big endian word at segment:offset.
 */
static inline void _GCPWrite(uint16_t segment,uint16_t offset,uint16_t data) {
    MCHPoke(_GCPAddress(segment,offset),(uint8_t)(data >> 8));
    MCHPoke(_GCPAddress(segment,offset + 1),(uint8_t)data);
}

/**
 * @brief      Read a big endian word from a 20 bit address (the command area).
 */
static inline uint16_t _GCPReadAt(uint32_t address) {
    return (uint16_t)((MCHPeek(address) << 8) | MCHPeek(address + 1));
}

// *******************************************************************************************
//
//                                      The pieces of a transfer
//
// *******************************************************************************************

/**
 * @brief      The logic operation : 0 source, 1 AND, 2 OR, 3 XOR, and 4-7 the same with
 *             the source inverted first.
 */
static inline uint16_t _GCPLogic(int operation,uint16_t src,uint16_t dst) {
    if (operation & 4) src = (uint16_t)~src;
    switch (operation & 3) {
        case 0:  return src;
        case 1:  return src & dst;
        case 2:  return src | dst;
        default: return src ^ dst;
    }
}

/**
 * @brief      For transparency : 1s across every pixel of the word that isn't 0.
 *
 * @param[in]  src    The source bits (16 / pixel width pixels)
 * @param[in]  shift  The pixel width as a power of 2 (0 : 1 bit ... 3 : 8 bits)
 */
static inline uint16_t _GCPOpaque(uint16_t src,int shift) {
    int width = 1 << shift;
    uint16_t pixel = (uint16_t)((1 << width) - 1);                                  // One pixel's bits, at the bottom.
    uint16_t result = 0;
    for (int at = 0;at < 16;at += width) {                                          // Each pixel, bottom first.
        if ((src >> at) & pixel) result |= (uint16_t)(pixel << at);
    }
    return result;
}

/**
 * @brief      The bits of destination word k inside the width. Bit positions are counted
 *             here from the top of the first word (0, the top of word 0 ; 16, the top of
 *             word 1 ...).
 *
 * @param[in]  k      The word
 * @param[in]  first  The first position in the width
 * @param[in]  end    The position after the last
 */
static inline uint16_t _GCPEdgeMask(int k,int first,int end) {
    int from = k * 16,to = from + 16;                                               // This word's positions.
    if (first > from) from = first;
    if (end < to) to = end;
    if (from >= to) return 0;
    uint32_t bits = (1u << (to - from)) - 1;                                        // (to - from) bits,
    return (uint16_t)(bits << (16 - (to - k * 16)));                                // ending at position to - 1.
}

/**
 * @brief      A source word of the stream : 0 before the first.
 *
 * @param[in]  b        The block
 * @param[in]  address  The line's first source word
 * @param[in]  first    The line's first word (read once for a source that doesn't
 *                      advance)
 * @param[in]  line     The line's source words read beforehand (right to left), or NULL
 * @param[in]  j        Which word (-1 : the one before the first)
 */
static inline uint16_t _GCPSourceWord(const GCPBLOCK *b,uint16_t address,uint16_t first,
                                                        const uint16_t *line,int j) {
    if (j < 0) return 0;
    if ((b->mode & MODE_ADVANCE) == 0) return first;                                // The same word all along.
    if (line != NULL) return line[j];
    return _GCPRead(b->srcSegment,(uint16_t)(address + j * 2));
}

/**
 * @brief      Right to left : the block's addresses and bits are those of the line's last
 *             (rightmost) pixel, its top bit, as the BIOS's BLT COPY gives them (F800:2E13,
 *             2E61). Moved here to the line's first pixel, so the transfer is worked out as
 *             left to right is.
 *
 * @param      address  The address, made the first pixel's
 * @param      bit      The bit, made the first pixel's
 * @param[in]  width    The width, in bits
 * @param[in]  pixel    Bits a pixel
 */
static void _GCPToFirstPixel(uint16_t *address,uint16_t *bit,int width,int pixel) {
    int end = (15 - (*bit & 15)) + pixel;                                           // After the last pixel's bits, counted
    int start = end - width;                                                        // from the top of the given word.
    int words = (start >= 0) ? start / 16 : -((15 - start) / 16);                   // Whole words to the left (floor),
    *address = (uint16_t)(*address + words * 2);
    *bit = (uint16_t)(15 - (start - words * 16));                                   // and the bit in that word.
}

/**
 * @brief      Collision detection : does any destination pixel, as it was before the write,
 *             match the collision value where the collision mask has 1s ? (The mask is the
 *             collision word's high byte, the value its low one ; "invert" makes a pixel
 *             that doesn't match the hit.) Only pixels the transfer writes are looked at.
 *             Worked out from the BIOS's GCP test (F800:6375-63AF), which with a mask of 0
 *             expects a collision ; how the hardware really compares isn't known.
 *
 * @param[in]  old     The destination word before the write
 * @param[in]  mask    The bits written
 * @param[in]  b       The block
 * @param[in]  shift   The pixel width as a power of 2
 */
static bool _GCPCollides(uint16_t old,uint16_t mask,const GCPBLOCK *b,int shift) {
    int width = 1 << shift;
    uint16_t pixel = (uint16_t)((1 << width) - 1);
    uint16_t compareMask = (uint16_t)((b->collision >> 8) & pixel);
    uint16_t value = (uint16_t)(b->collision & pixel);
    bool invert = (b->mode & MODE_INVERT_HIT) != 0;
    for (int at = 0;at < 16;at += width) {
        if (((mask >> at) & pixel) == 0) continue;                                  // Not written.
        bool match = ((((old >> at) & pixel) ^ value) & compareMask) == 0;
        if (match != invert) return true;
    }
    return false;
}

// *******************************************************************************************
//
//                                          The transfers
//
// *******************************************************************************************

/**
 * @brief      Pattern fill : one source word, written width / 2 times along the
 *             destination's first line. (As MAME has it, from the BIOS's use : the BIOS
 *             fills a buffer with it. Whether width is really in bytes here, and what
 *             height does, isn't known.)
 */
static void _GCPPattern(const GCPBLOCK *b) {
    uint16_t pattern = _GCPRead(b->srcSegment,b->srcAddress);
    uint16_t dst = b->dstAddress;
    for (int w = 0;w < b->width / 2;w++) {
        _GCPWrite(b->dstSegment,dst,pattern);
        dst += 2;
    }
}

/**
 * @brief      Fast : whole words copied, (width + 15) / 16 a line, no bits, masks or logic.
 *             (The BIOS never asks for it right to left.)
 */
static void _GCPFast(const GCPBLOCK *b) {
    int words = (b->width + 15) / 16;
    uint16_t src = b->srcAddress,dst = b->dstAddress;
    for (int y = 0;y < b->height;y++) {
        for (int w = 0;w < words;w++) {
            _GCPWrite(b->dstSegment,(uint16_t)(dst + w * 2),_GCPRead(b->srcSegment,(uint16_t)(src + w * 2)));
        }
        src += b->srcStep;
        dst += b->dstStep;
    }
}

#define LINE_WORDS      (4098)                                                      // Most source words a line can need.

/**
 * @brief      The normal transfer : bit by bit (16 at a time). See the top.
 *
 *             Right to left (the BIOS uses it when a copy overlaps itself on the same
 *             lines) is done as the same transfer left to right, with each line's source
 *             read before any of it is written : what working leftwards is for. (Where
 *             the hardware would smear an overlapping copy run the "wrong" way, this
 *             doesn't.)
 *
 * @return     A collision was found.
 */
static bool _GCPNormal(const GCPBLOCK *block) {
    if (block->width == 0) return false;
    GCPBLOCK copy = *block;
    const GCPBLOCK *b = &copy;
    int pixelShift = (b->mode >> MODE_PIXEL_SHIFT) & 3;
    bool rightToLeft = (b->mode & MODE_RIGHT_TO_LEFT) != 0;
    if (rightToLeft) {                                                              // To the first pixels.
        _GCPToFirstPixel(&copy.srcAddress,&copy.srcBit,b->width,1 << pixelShift);
        _GCPToFirstPixel(&copy.dstAddress,&copy.dstBit,b->width,1 << pixelShift);
    }
    int dstBit = b->dstBit & 15,srcBit = b->srcBit & 15;
    int first = 15 - dstBit;                                                        // The width's positions in the
    int end = first + b->width;                                                     // destination line.
    int words = (end + 15) / 16;                                                    // Destination words a line.
    int offset = dstBit - srcBit;                                                   // Source stream offset (-15 .. 15).
    int operation = (b->mode >> MODE_LOGIC_SHIFT) & 7;
    bool transparent = (b->mode & MODE_TRANSPARENT) != 0;
    bool collide = (b->mode & MODE_COLLIDE) != 0;
    bool collided = false;
    int rotate = 15 - dstBit;                                                       // The write mask : its top bit is at
    uint16_t writeMask = (uint16_t)((b->writeMask >> rotate) | (b->writeMask << ((16 - rotate) & 15)));   // the first pixel.

    static uint16_t line[LINE_WORDS];                                               // A line's source (right to left).
    int lineWords = (words * 16 + offset) / 16 + 2;                                 // (The last word k needs, and one.)
    if (lineWords > LINE_WORDS) lineWords = LINE_WORDS;

    uint16_t src = b->srcAddress,dst = b->dstAddress;
    for (int y = 0;y < b->height;y++) {
        uint16_t firstWord = _GCPRead(b->srcSegment,src);                           // (For a source that doesn't advance.)
        const uint16_t *read = NULL;
        if (rightToLeft && (b->mode & MODE_ADVANCE)) {                              // The line's source, first.
            for (int j = 0;j < lineWords;j++) line[j] = _GCPRead(b->srcSegment,(uint16_t)(src + j * 2));
            read = line;
        }
        for (int k = 0;k < words;k++) {
            int at = k * 16 + offset;                                               // This word's place in the source :
            int j = (at < 0) ? -1 : at / 16;                                        // word j, bit r (from the top).
            int r = at - j * 16;
            uint32_t pair = ((uint32_t)_GCPSourceWord(b,src,firstWord,read,j) << 16) |
                            _GCPSourceWord(b,src,firstWord,read,j + 1);
            uint16_t source = (uint16_t)(pair >> (16 - r)) & b->srcMask;            // (r = 0 : the word j itself.)

            uint16_t mask = _GCPEdgeMask(k,first,end) & writeMask;
            if (transparent) mask &= _GCPOpaque(source,pixelShift);                 // (Zero before the NOT.)
            if (mask == 0) continue;
            uint16_t address = (uint16_t)(dst + k * 2);
            uint16_t old = _GCPRead(b->dstSegment,address);
            if (collide && !collided) collided = _GCPCollides(old,mask,b,pixelShift);
            uint16_t result = _GCPLogic(operation,source,old);
            _GCPWrite(b->dstSegment,address,(uint16_t)((old & ~mask) | (result & mask)));
        }
        if (b->mode & MODE_ADVANCE) src += b->srcStep;                              // (Not advancing : the same source.)
        dst += b->dstStep;
    }
    return collided;
}

/**
 * @brief      How many words a transfer reads and writes : how long it takes. (See the top.)
 */
static int _GCPAccesses(const GCPBLOCK *b) {
    if (b->mode & MODE_PATTERN) return b->width / 2;                                // Only writes.
    if (b->mode & MODE_FAST) return (b->width + 15) / 16 * 2 * b->height;           // Read and write.
    int words = (15 - (b->dstBit & 15) + b->width + 15) / 16;                       // Destination words a line :
    int each = 2;                                                                   // read, changed and written back,
    if (b->mode & MODE_ADVANCE) each++;                                             // and a word of source, if it moves on.
    return words * each * b->height;
}

/**
 * @brief      Read the parameter block at segment:offset and do the transfer.
 */
static bool _GCPTransfer(uint16_t segment,uint16_t offset,int *accesses) {
    GCPBLOCK b;
    uint16_t *field[] = { &b.mode,&b.srcAddress,&b.srcBit,&b.dstAddress,&b.dstBit,&b.width,&b.height,
                          &b.srcStep,&b.dstStep,&b.srcMask,&b.srcSegment,&b.dstSegment,&b.writeMask,&b.collision };
    for (int i = 0;i < 14;i++) *field[i] = _GCPRead(segment,(uint16_t)(offset + i * 2));

    if (started <= 64) {                                                            // The first few, logged.
        LOG("GCP : mode %04X src %04X:%04X.%d dst %04X:%04X.%d %d x %d steps %d,%d masks %04X %04X",
            b.mode,b.srcSegment,b.srcAddress,b.srcBit,b.dstSegment,b.dstAddress,b.dstBit,b.width,b.height,
            (int16_t)b.srcStep,(int16_t)b.dstStep,b.srcMask,b.writeMask);
    }
    *accesses = _GCPAccesses(&b);
    if (b.mode & MODE_PATTERN) {
        _GCPPattern(&b);
    } else if (b.mode & MODE_FAST) {
        _GCPFast(&b);
    } else {
        return _GCPNormal(&b);
    }
    return false;
}

// *******************************************************************************************
//
//                                          The port
//
// *******************************************************************************************

/**
 * @brief      The transfer is over : the status, the 80186's TEST pin, and the interrupt.
 */
static void _GCPDone(void) {
    running = cpu86.testBusy = false;
    MCHPoke(COMMAND_STATUS + 1,MCHPeek(COMMAND_STATUS + 1) | doneStatus);
    if (doneInterrupt) SUPSetGCPInterrupt(true);
}

/**
 * @brief      Any write to 8300 starts the GCP ; any write to 8340 clears its interrupt.
 *             (A word OUT is two byte writes : only the even port counts, so a word
 *             starts it once.)
 *
 *             The interrupt : when a transfer is done and global mode bit 1 is set, the
 *             GCP asserts its interrupt, which shares INT3 with the supervisory 8042 and
 *             can be read on the 8042's P1 bit 7 (supervisor.c). It stays until 8340 is
 *             written. (Worked out from the BIOS's INT3 handler, F800:14D0 : MAME has no
 *             GCP interrupt.)
 */
void GCPWrite(uint16_t port,uint8_t data) {
    (void)data;
    uint64_t now = MCHCyclesNow();
    if (port & 1) return;
    if ((port & ~1) == PORT_CLEAR) {
        SUPSetGCPInterrupt(false);
        return;
    }
    if (running) _GCPDone();                                                        // (Started again before it was done : what
                                                                                    // that really does isn't known.)
    started++;
    int accesses = 0;
    uint16_t mode = _GCPReadAt(COMMAND_MODE);
    bool collided = false;
    uint16_t kind = mode & ~GLOBAL_INTERRUPT;
    if (kind == 0x0005 || kind == 0x0101) {                                         // The two the BIOS uses for a transfer.
        collided = _GCPTransfer(_GCPReadAt(COMMAND_SEGMENT),_GCPReadAt(COMMAND_OFFSET),&accesses);
    } else if (unknownModes++ < 16) {                                               // (0501 : the BIOS waits for done, and
        LOG("GCP : global mode %04X not known : nothing done",mode);                // uses no result. Set up ?)
    }
    doneStatus = STATUS_DONE | (collided ? STATUS_COLLISION : 0);
    doneInterrupt = (mode & GLOBAL_INTERRUPT) != 0;
    doneAt = now + (uint64_t)(accesses + SETUP_ACCESSES) * CYCLES_PER_ACCESS;
    running = cpu86.testBusy = true;
    CPU86StopExecution();                                                           // The machine looks again at how long the
}                                                                                   // 80186 can run for.

/**
 * @brief      80186 cycles until the transfer ends (a very large number if there is none).
 */
uint32_t GCPCyclesToDone(uint64_t now) {
    if (!running) return 0xFFFFFFFF;
    return (doneAt > now) ? (uint32_t)(doneAt - now) : 0;
}

/**
 * @brief      End the transfer, if its time is up.
 */
void GCPSync(uint64_t now) {
    if (running && now >= doneAt) _GCPDone();
}

/**
 * @brief      8300 reads nothing.
 */
uint8_t GCPRead(uint16_t port) {
    (void)port;
    return 0xFF;
}

/**
 * @brief      Reset : nothing is running.
 */
void GCPReset(void) {
    started = 0;
    unknownModes = 0;
    running = cpu86.testBusy = false;
}
