// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      fdc.c
//      Purpose :   The floppy disk controller : an Intel 8272, at the level of its commands
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk)
//
// *******************************************************************************************
// *******************************************************************************************
//
//      In the expansion unit : an 8272 and one or two 5.25" drives. The ports :
//
//          8050    write : bit 0 the drive (for its motor), bit 1 motor on, bit 2 resets
//                  the 8272 (high, then low). (The BIOS's F800:0B7E and 0BFC.)
//          8054    the DMA's data port : 80186 DMA channel 1 reads or writes it, a byte for
//                  each DRQ1. A count (8058) runs down with each, and at 0 gives the 8272
//                  its terminal count (TC), which ends the transfer.
//          8058    the count : the BIOS writes the bytes to transfer less one (F800:0DC7).
//          805C    read : clears the interrupt.
//          8060    the 8272's main status register.
//          8062    the 8272's data register : commands in, results out.
//
//      The 8272's interrupt is latched on its rising edge, and the latch (cleared by
//      reading 805C) is INT0 (level triggered : the BIOS sets FF38 to 13) and, inverted,
//      the supervisory 8042's T1 *(MAME)*. INT0 and DRQ1 are shared with the IBM trap
//      (trap.c : machine.c's MCHSetINT0 and MCHSetDRQ1).
//
//      The commands : specify, sense drive status, recalibrate, seek, sense interrupt
//      status, read data, read deleted data, write data, write deleted data, read ID, read
//      track, format track ; others are invalid. A command runs a little after its last
//      byte (a seek for the time its steps take, from specify's step rate), counted in
//      scanlines (FDCEndOfLine). Then a read or write moves its data through DMA at once,
//      byte by byte, until TC (or the end of the track's sectors, EOT).
//
//      The disks themselves are disk.c's.
//
// *******************************************************************************************
// *******************************************************************************************

#include "mindset_module_local.h"

#define MSR_RQM             (0x80)                                                  // Ready for a byte,
#define MSR_DIO             (0x40)                                                  // from the 8272 to the CPU,
#define MSR_EXM             (0x20)                                                  // executing (without DMA),
#define MSR_CB              (0x10)                                                  // busy with a command ; bits 0-3
                                                                                    // the drives seeking.

#define ST0_ABNORMAL        (0x40)                                                  // IC = 01 : ended abnormally,
#define ST0_INVALID         (0x80)                                                  // IC = 10 : not a command,
#define ST0_READY_CHANGE    (0xC0)                                                  // IC = 11 : a drive's ready changed.
#define ST0_SEEK_END        (0x20)
#define ST0_EQUIPMENT       (0x10)                                                  // (Recalibrate didn't find track 0.)
#define ST0_NOT_READY       (0x08)
#define ST1_END_CYLINDER    (0x80)                                                  // Past EOT.
#define ST1_OVERRUN         (0x10)
#define ST1_NO_DATA         (0x04)                                                  // The sector isn't there.
#define ST1_NOT_WRITABLE    (0x02)
#define ST1_MISSING_ADDRESS (0x01)
#define ST2_CONTROL_MARK    (0x40)                                                  // A deleted sector read (not kept).
#define ST3_READY           (0x20)
#define ST3_TRACK_0         (0x10)
#define ST3_TWO_SIDE        (0x08)

#define CMD_READ_TRACK      (0x02)                                                  // The commands (the low 5 bits ; the
#define CMD_SPECIFY         (0x03)                                                  // top 3 are MT, MF, SK).
#define CMD_SENSE_DRIVE     (0x04)
#define CMD_WRITE           (0x05)
#define CMD_READ            (0x06)
#define CMD_RECALIBRATE     (0x07)
#define CMD_SENSE_INTERRUPT (0x08)
#define CMD_WRITE_DELETED   (0x09)
#define CMD_READ_ID         (0x0A)
#define CMD_READ_DELETED    (0x0C)
#define CMD_FORMAT          (0x0D)
#define CMD_SEEK            (0x0F)
#define CMD_MT              (0x80)                                                  // Multi track : on to side 1.

#define LINES_PER_MS        (16)                                                    // (15,720 scanlines a second.)
#define DATA_DELAY_LINES    (24)                                                    // Head load and finding the sector.
#define OVERRUN_LINES       (16)                                                    // DRQ not served for this long : overrun.
#define CYLINDERS           (42)                                                    // The drive's head goes no further.

typedef enum { PHASE_COMMAND,PHASE_WAIT,PHASE_DATA,PHASE_RESULT } PHASE;

static PHASE phase;
static uint8_t command[9];                                                          // The command's bytes,
static int commandBytes,commandNeeded;                                              // so far, and in all.
static uint8_t result[7];                                                           // The result's bytes,
static int resultBytes,resultAt;                                                    // and the next to read.
static int waitLines;                                                               // Lines until the command runs.

static uint8_t control;                                                             // 8050, as last written.
static uint16_t dmaCount;                                                           // 8058 : bytes to TC, less one.
static bool terminalCount;                                                          // TC has come.
static bool noDMA;                                                                  // Specify's ND : data by 8062.
static int stepMs = 8;                                                              // Specify's step rate.

static int cylinder[4];                                                             // Each drive's head position (PCN).
static int seekLines[4];                                                            // Each drive's seek, lines to go.
static int seekTarget[4];
static uint8_t pendingST0[4];                                                       // Interrupts not yet sensed (0 :
static bool pending[4];                                                             // none) : seek ends, ready changes.

static bool fdcInterrupt;                                                           // The 8272's INT pin,
static bool latch;                                                                  // and the latch on its rising edge.

static int drive,side;                                                              // The transfer : its drive and head,
static uint8_t idC,idH,idR,idN,eot;                                                 // the sector it is at, EOT,
static DSKSECTOR *sector;                                                           // that sector's data,
static int offset;                                                                  // where in it,
static bool writing,formatting;                                                     // and which way.
static uint8_t formatIds[4 * 32];                                                   // Format : the IDs given,
static int formatAt;                                                                // so far.
static int idlesince;                                                               // Lines DRQ has waited.
static int resetLines;                                                              // After a reset : lines until its
                                                                                    // "ready changed" interrupt.
#define RESET_LINES         (8)                                                     // (The 8272 polls the drives' ready
                                                                                    // lines first ; the BIOS clears the
                                                                                    // latch, 805C, before it waits.)

static void _FDCFinish(uint8_t st0,uint8_t st1,uint8_t st2);

// *******************************************************************************************
//
//                                          The interrupt
//
// *******************************************************************************************

/**
 * @brief      INT0 (and the 8042's T1) from the latch.
 */
static void _FDCUpdateInterrupt(void) {
    MCHSetINT0(INT0_FDC,latch);
}

/**
 * @brief      The 8272's INT pin : its rising edge sets the latch.
 */
static void _FDCSetInterrupt(bool on) {
    if (on && !fdcInterrupt) {
        latch = true;
        _FDCUpdateInterrupt();
    }
    fdcInterrupt = on;
}

/**
 * @brief      The latch, for the supervisory 8042's T1 (which reads it inverted).
 */
bool FDCInterrupt(void) {
    return latch;
}

// *******************************************************************************************
//
//                                      Finding sectors
//
// *******************************************************************************************

/**
 * @brief      The sector of the track under the head with this ID, or NULL.
 */
static DSKSECTOR *_FDCFind(uint8_t c,uint8_t h,uint8_t r,uint8_t n) {
    int count;
    DSKSECTOR *s = DSKTrack(drive,cylinder[drive],side,&count);
    for (int i = 0;i < count;i++) {
        if (s[i].c == c && s[i].h == h && s[i].r == r && s[i].n == n) return &s[i];
    }
    return NULL;
}

/**
 * @brief      The ID the result gives after a read or write : the next sector's (from EOT,
 *             sector 1 of the next side with MT, or of the next cylinder).
 */
static void _FDCNextID(void) {
    if (idR != eot) {
        idR++;
        return;
    }
    idR = 1;
    if ((command[0] & CMD_MT) && idH == 0) {
        idH = 1;
    } else {
        idC++;
        if (command[0] & CMD_MT) idH = 0;
    }
}

/**
 * @brief      Move on to the transfer's next sector (after one is done).
 *
 * @return     false if the transfer has ended (and its result is set).
 */
static bool _FDCNextSector(void) {
    if (terminalCount) {                                                            // TC : done, as it should end.
        _FDCNextID();
        _FDCFinish(0,0,0);
        return false;
    }
    if (idR == eot) {                                                               // At EOT : on to side 1 (MT), or
        if ((command[0] & CMD_MT) && idH == 0) {                                    // the end (without TC, abnormal).
            idH = 1;side = 1;idR = 1;
        } else {
            _FDCNextID();
            _FDCFinish(ST0_ABNORMAL,ST1_END_CYLINDER,0);
            return false;
        }
    } else {
        idR++;
    }
    sector = _FDCFind(idC,idH,idR,idN);
    offset = 0;
    if (sector == NULL) {
        _FDCFinish(ST0_ABNORMAL,ST1_NO_DATA,0);
        return false;
    }
    return true;
}

// *******************************************************************************************
//
//                                          Results
//
// *******************************************************************************************

/**
 * @brief      The result phase : these bytes to read, and the interrupt.
 */
static void _FDCResult(const uint8_t *bytes,int count,bool interrupt) {
    memcpy(result,bytes,(size_t)count);
    resultBytes = count;resultAt = 0;
    phase = PHASE_RESULT;
    MCHSetDRQ1(DRQ1_FDC,false);
    if (interrupt) _FDCSetInterrupt(true);
}

/**
 * @brief      A read, write, read ID or format has ended : ST0-ST2 and the ID.
 */
static void _FDCFinish(uint8_t st0,uint8_t st1,uint8_t st2) {
    uint8_t bytes[7] = { (uint8_t)(st0 | (side << 2) | drive),st1,st2,idC,idH,idR,idN };
    _FDCResult(bytes,7,true);
}

/**
 * @brief      An interrupt that Sense Interrupt Status will report : ST0 (and the PCN).
 */
static void _FDCPost(int unit,uint8_t st0) {
    pending[unit] = true;
    pendingST0[unit] = st0;
    _FDCSetInterrupt(true);
}

// *******************************************************************************************
//
//                                      Running commands
//
// *******************************************************************************************

/**
 * @brief      How many bytes a command has (its first byte's low 5 bits) ; 1 for one that
 *             isn't known (it is invalid).
 */
static int _FDCLength(uint8_t first) {
    switch (first & 0x1F) {
        case CMD_READ_TRACK: case CMD_WRITE: case CMD_READ: case CMD_WRITE_DELETED: case CMD_READ_DELETED:
            return 9;
        case CMD_SPECIFY: case CMD_SEEK:
            return 3;
        case CMD_SENSE_DRIVE: case CMD_RECALIBRATE: case CMD_READ_ID:
            return 2;
        case CMD_FORMAT:
            return 6;
        default:
            return 1;
    }
}

/**
 * @brief      Start a seek (or recalibrate : to 0) on a drive : it ends, with an interrupt,
 *             after its steps. The 8272 isn't busy meanwhile.
 */
static void _FDCSeek(int unit,int target) {
    if (target >= CYLINDERS) target = CYLINDERS - 1;
    int steps = abs(target - cylinder[unit]);
    seekTarget[unit] = target;
    seekLines[unit] = 1 + steps * stepMs * LINES_PER_MS;
}

/**
 * @brief      Begin a read or write's data : the first sector found, and DRQ.
 */
static void _FDCStartData(void) {
    if (!DSKPresent(drive)) {
        _FDCFinish(ST0_ABNORMAL | ST0_NOT_READY,0,0);
        return;
    }
    if (formatting) {
        formatAt = 0;
    } else {
        sector = _FDCFind(idC,idH,idR,idN);
        offset = 0;
        if (sector == NULL) {
            _FDCFinish(ST0_ABNORMAL,ST1_NO_DATA,0);
            return;
        }
    }
    phase = PHASE_DATA;
    idlesince = 0;
    if (!noDMA) MCHSetDRQ1(DRQ1_FDC,true);                                          // (DMA moves it all, now.)
}

/**
 * @brief      Run the command just given (when its wait is over).
 */
static void _FDCExecute(void) {
    uint8_t op = command[0] & 0x1F;
    drive = command[1] & 3;
    side = (command[1] >> 2) & 1;
    if (drive >= DSK_DRIVES) drive = DSK_DRIVES - 1;                                // (Two drives.)
    terminalCount = false;
    writing = formatting = false;
    switch (op) {
        case CMD_READ: case CMD_READ_DELETED: case CMD_WRITE: case CMD_WRITE_DELETED: case CMD_READ_TRACK:
            idC = command[2];idH = command[3];idR = command[4];idN = command[5];eot = command[6];
            writing = (op == CMD_WRITE || op == CMD_WRITE_DELETED);
            if (op == CMD_READ_TRACK) {                                             // Read track : from the first
                int count;                                                          // sector on the track.
                DSKSECTOR *s = DSKTrack(drive,cylinder[drive],side,&count);
                if (count > 0) { idC = s[0].c;idH = s[0].h;idR = s[0].r;idN = s[0].n; }
            }
            _FDCStartData();
            break;
        case CMD_FORMAT:
            idN = command[2];eot = command[3];                                      // N, sectors (SC).
            formatting = true;
            _FDCStartData();
            break;
        case CMD_READ_ID: {
            int count;
            DSKSECTOR *s = DSKTrack(drive,cylinder[drive],side,&count);
            static int turn = 0;                                                    // (The next to come round.)
            if (!DSKPresent(drive)) {
                _FDCFinish(ST0_ABNORMAL | ST0_NOT_READY,0,0);
            } else if (count == 0) {
                _FDCFinish(ST0_ABNORMAL,ST1_MISSING_ADDRESS,0);
            } else {
                DSKSECTOR *x = &s[turn++ % count];
                idC = x->c;idH = x->h;idR = x->r;idN = x->n;
                _FDCFinish(0,0,0);
            }
            break;
        }
        default:
            phase = PHASE_COMMAND;
            break;
    }
}

/**
 * @brief      A command's last byte has come : those without an execution phase are done
 *             now ; the rest wait a little (DATA_DELAY_LINES), as the drive would.
 */
static void _FDCCommand(void) {
    uint8_t op = command[0] & 0x1F;
    int unit = command[1] & 3;
    MCHDiskUsed();                                                                  // (Run flat out a while : main.c.)
    switch (op) {
        case CMD_SPECIFY:
            stepMs = 16 - (command[1] >> 4);                                        // SRT : (16 - n) ms a step.
            noDMA = (command[2] & 1) != 0;
            phase = PHASE_COMMAND;
            return;
        case CMD_SENSE_DRIVE: {
            uint8_t st3 = (uint8_t)(command[1] & 7);
            if (unit < DSK_DRIVES) {
                st3 |= ST3_READY;                                                   // (A 5.25" drive : always ready.)
                if (cylinder[unit] == 0) st3 |= ST3_TRACK_0;
                if (DSKDoubleSided(unit)) st3 |= ST3_TWO_SIDE;
            }
            _FDCResult(&st3,1,false);
            return;
        }
        case CMD_RECALIBRATE:
        case CMD_SEEK:
            _FDCSeek(unit,op == CMD_SEEK ? command[2] : 0);
            phase = PHASE_COMMAND;
            return;
        case CMD_SENSE_INTERRUPT: {
            for (int u = 0;u < 4;u++) {
                if (!pending[u]) continue;
                pending[u] = false;
                uint8_t bytes[2] = { pendingST0[u],(uint8_t)cylinder[u] };
                bool more = false;
                for (int v = 0;v < 4;v++) more |= pending[v];
                _FDCResult(bytes,2,false);
                if (!more) _FDCSetInterrupt(false);
                return;
            }
            uint8_t invalid = ST0_INVALID;                                          // Nothing to sense.
            _FDCResult(&invalid,1,false);
            return;
        }
        case CMD_READ: case CMD_READ_DELETED: case CMD_WRITE: case CMD_WRITE_DELETED: case CMD_READ_TRACK:
        case CMD_READ_ID: case CMD_FORMAT:
            phase = PHASE_WAIT;
            waitLines = DATA_DELAY_LINES;
            return;
        default: {                                                                  // Invalid.
            uint8_t invalid = ST0_INVALID;
            _FDCResult(&invalid,1,false);
            return;
        }
    }
}

// *******************************************************************************************
//
//                                          The data
//
// *******************************************************************************************

/**
 * @brief      The next byte of a read, for the DMA (or 8062 without it).
 */
static uint8_t _FDCReadByte(void) {
    if (phase != PHASE_DATA || writing || formatting || sector == NULL) return 0xFF;
    idlesince = 0;
    uint8_t data = sector->data[offset++];
    if (offset >= sector->size) _FDCNextSector();
    return data;
}

/**
 * @brief      The next byte of a write or format, from the DMA (or 8062).
 */
static void _FDCWriteByte(uint8_t data) {
    if (phase != PHASE_DATA || !(writing || formatting)) return;
    idlesince = 0;
    if (formatting) {                                                               // Format : 4 bytes of ID a
        if (formatAt < (int)sizeof(formatIds)) formatIds[formatAt] = data;          // sector.
        formatAt++;
        if (formatAt >= eot * 4 || terminalCount) {
            int count = formatAt / 4;
            if (count > 32) count = 32;
            DSKFormat(drive,cylinder[drive],side,formatIds,count,command[5]);
            _FDCFinish(0,0,0);
        }
        return;
    }
    sector->data[offset++] = data;
    if (offset >= sector->size) {
        DSKWritten(drive);
        _FDCNextSector();
    }
}

/**
 * @brief      The DMA's access to 8054 : the count runs down, and at 0 gives TC.
 */
static void _FDCCount(void) {
    if (dmaCount == 0) {
        terminalCount = true;
    } else {
        dmaCount--;
    }
}

// *******************************************************************************************
//
//                                          The ports
//
// *******************************************************************************************

/**
 * @brief      The main status register.
 */
static uint8_t _FDCStatus(void) {
    uint8_t msr = 0;
    for (int u = 0;u < 4;u++) if (seekLines[u] > 0) msr |= (uint8_t)(1 << u);
    switch (phase) {
        case PHASE_COMMAND: msr |= MSR_RQM | (commandBytes > 0 ? MSR_CB : 0);break;
        case PHASE_WAIT:    msr |= MSR_CB;break;
        case PHASE_DATA:    msr |= MSR_CB | (noDMA ? MSR_RQM | MSR_EXM | (writing || formatting ? 0 : MSR_DIO) : 0);break;
        case PHASE_RESULT:  msr |= MSR_RQM | MSR_DIO | MSR_CB;break;
    }
    return msr;
}

/**
 * @brief      The 8272 reset (8050 bit 2) : idle, and soon a "ready changed" interrupt for
 *             drive 0, which the BIOS senses (it expects ST0 C0 : F800:0BA6).
 */
static void _FDCReset(void) {
    phase = PHASE_COMMAND;
    commandBytes = resultBytes = resultAt = 0;
    for (int u = 0;u < 4;u++) { pending[u] = false;seekLines[u] = 0; }
    MCHSetDRQ1(DRQ1_FDC,false);
    fdcInterrupt = false;
    resetLines = RESET_LINES;
}

/**
 * @brief      Read the FDC's ports (8054 data, 805C clear, 8060 status, 8062 data).
 */
uint8_t FDCRead(uint16_t port) {
    switch (port & ~1) {
        case 0x8054:
            _FDCCount();
            return _FDCReadByte();
        case 0x805C:
            latch = false;
            _FDCUpdateInterrupt();
            return 0xFF;
        case 0x8060:
            return (port & 1) ? 0xFF : _FDCStatus();
        case 0x8062:
            if (port & 1) return 0xFF;
            if (phase == PHASE_DATA && noDMA) return _FDCReadByte();
            if (phase != PHASE_RESULT) return 0xFF;
            if (resultAt == 0) _FDCSetInterrupt(false);                             // (A result read : INT off.)
            uint8_t data = result[resultAt++];
            if (resultAt >= resultBytes) phase = PHASE_COMMAND;
            commandBytes = 0;
            return data;
    }
    return 0xFF;
}

/**
 * @brief      Write the FDC's ports (8050 control, 8054 data, 8058 count, 8062 data).
 */
void FDCWrite(uint16_t port,uint8_t data) {
    switch (port) {
        case 0x8050:
            if ((data & 4) && !(control & 4)) LOG("FDC : reset");
            if (!(data & 4) && (control & 4)) _FDCReset();                          // Reset : high, then low.
            if ((data ^ control) & 2) LOG("FDC : drive %d motor %s",data & 1,(data & 2) ? "on" : "off");
            control = data;
            return;
        case 0x8054: case 0x8055:
            _FDCCount();
            _FDCWriteByte(data);
            return;
        case 0x8058:
            dmaCount = (uint16_t)((dmaCount & 0xFF00) | data);
            return;
        case 0x8059:
            dmaCount = (uint16_t)((dmaCount & 0x00FF) | (data << 8));
            return;
        case 0x8062:
            if (phase == PHASE_DATA && noDMA) {
                _FDCWriteByte(data);
                return;
            }
            if (phase != PHASE_COMMAND) return;
            if (commandBytes == 0) commandNeeded = _FDCLength(data);
            command[commandBytes++] = data;
            if (commandBytes >= commandNeeded) {
                commandBytes = 0;
                _FDCCommand();
            }
            return;
    }
}

/**
 * @brief      Once a scanline : seeks step, a command waiting runs, an unserved DRQ ends
 *             in an overrun.
 */
void FDCEndOfLine(void) {
    for (int u = 0;u < 4;u++) {
        if (seekLines[u] > 0 && --seekLines[u] == 0) {                              // A seek done.
            cylinder[u] = seekTarget[u];
            uint8_t st0 = (uint8_t)(ST0_SEEK_END | u);
            if (u >= DSK_DRIVES) st0 |= ST0_ABNORMAL | ST0_EQUIPMENT;               // (No such drive.)
            _FDCPost(u,st0);
        }
    }
    if (resetLines > 0 && --resetLines == 0) _FDCPost(0,ST0_READY_CHANGE);          // After a reset.
    if (phase == PHASE_WAIT && --waitLines <= 0) _FDCExecute();
    if (phase == PHASE_DATA && !noDMA && ++idlesince > OVERRUN_LINES) {             // The DMA never came.
        LOG("FDC : overrun (DMA not set up ?)");
        _FDCFinish(ST0_ABNORMAL,ST1_OVERRUN,0);
    }
}

/**
 * @brief      Power on.
 */
void FDCReset(void) {
    control = 0;
    dmaCount = 0;
    noDMA = false;
    for (int u = 0;u < 4;u++) cylinder[u] = 0;
    _FDCReset();
    resetLines = 0;                                                                 // (Nothing until the BIOS resets it.)
    latch = false;
    _FDCUpdateInterrupt();
}
