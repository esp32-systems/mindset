// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      rs232.c
//      Purpose :   The RS-232 module : an INS8250 UART, in the second module bay
//      Date :      26th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The 8250's registers are on the even bytes of its bay (80C0-80FF), and repeat
//      through it :
//
//          +0  read what was received, write what to send (with DLAB : the divisor, low)
//          +2  which interrupts are wanted (with DLAB : the divisor, high)
//          +4  which interrupt it is : 6 a line error, 4 received, 2 ready to send, 0 modem,
//              1 none
//          +6  the line's format : bits 0-1 data bits - 5, bit 2 two stop bits, 3 parity,
//              4 even, 6 break, 7 DLAB
//          +8  modem control : DTR, RTS, OUT1, OUT2, loopback
//          +A  the line's state : 0 received, 1 one was lost, 5 ready to send, 6 all sent
//          +C  the modem's state, each input's changes in bits 0-3
//          +E  a byte to keep things in
//
//      Its clock is 1.5MHz, not a PC's 1.8432MHz : the BIOS's divisors (F800:1292) are 852,
//      625, 313 ... 10, for 110 to 9600 baud.
//
//      It interrupts on INT0, whose BIOS handler (F800:0E64) goes on to this module's
//      (F800:19FE), and its interrupt is bit 7 of its ID too. On a PC OUT2 has to be 1 for
//      the interrupt to get out. The trap inverts that bit in what a PC's program writes,
//      and the BIOS leaves it 0 and expects interrupts : so here it has to be 0.
//
//      The other end is the board's UEXT connector, or a TCP port on a PC (common_module.h's
//      COMUart). It has only the two data lines, so CTS, DSR and carrier are always there.
//      Bytes go and come no faster than the baud rate, counted in scanlines.
//
// *******************************************************************************************

#include "mindset_module_local.h"

#define CLOCK           (1500000)
#define LINES_PER_SECOND (MCH_LINES_PER_FRAME * MCH_FRAMES_PER_SECOND)

#define IER_RECEIVED    (0x01)
#define IER_READY       (0x02)
#define IER_LINE        (0x04)
#define IER_MODEM       (0x08)
#define LCR_PARITY      (0x08)
#define LCR_EVEN        (0x10)
#define LCR_DLAB        (0x80)
#define MCR_OUT2        (0x08)
#define MCR_LOOP        (0x10)
#define LSR_RECEIVED    (0x01)
#define LSR_LOST        (0x02)
#define LSR_ERRORS      (0x1E)
#define LSR_READY       (0x20)
#define LSR_ALL_SENT    (0x40)
#define MODEM_PRESENT   (0xB0)                                                      // CTS, DSR and carrier

static uint8_t ier,lcr,mcr,lsr,msr,scratch,received,holding,shifting;
static uint16_t divisor;
static bool readyInterrupt;                                                         // Sending is ready, and it hasn't been told
static bool isUsed;                                                                 // Its speed has been set
static int sendLeft,receiveLeft;                                                    // Until the byte is sent, and until the next can
                                                                                    // come (in 1/15,720ths of a second x the baud rate)
static int baud,bitsPerByte;

/**
 * @brief      The speed or format was changed : work it out, and tell the other end.
 */
static void _Setup(void) {
    baud = CLOCK / 16 / ((divisor == 0) ? 1 : divisor);
    const int dataBits = 5 + (lcr & 3);
    bitsPerByte = 1 + dataBits + ((lcr & LCR_PARITY) ? 1 : 0) + ((lcr & 4) ? 2 : 1);
    if (divisor == 0) return;
    static const int rates[] = { 50,75,110,150,300,600,1200,1800,2000,2400,3600,4800,7200,9600,19200,31250,38400 };
    int real = baud;                                                                // 1.5MHz doesn't divide exactly : the
    for (unsigned i = 0;i < sizeof(rates) / sizeof(rates[0]);i++) {                 // rate that was meant, if it is near one.
        const int d = baud - rates[i];
        if (((d < 0) ? -d : d) * 25 < rates[i]) real = rates[i];
    }
    COMUartSetup(real,dataBits,(lcr & LCR_PARITY) ? ((lcr & LCR_EVEN) ? 2 : 1) : 0);
    isUsed = true;
}

/**
 * @brief      What it would interrupt for, as its register says it.
 */
static uint8_t _Cause(void) {
    if ((ier & IER_LINE) && (lsr & LSR_ERRORS)) return 6;
    if ((ier & IER_RECEIVED) && (lsr & LSR_RECEIVED)) return 4;
    if ((ier & IER_READY) && readyInterrupt) return 2;
    if ((ier & IER_MODEM) && (msr & 0x0F)) return 0;
    return 1;
}

static bool _IsInterrupting(void) {
    return _Cause() != 1 && !(mcr & MCR_OUT2);
}

static void _Update(void) {
    MCHSetINT0(INT0_RS232,_IsInterrupting());
}

static void _Received(uint8_t byte) {
    if (lsr & LSR_RECEIVED) lsr |= LSR_LOST;
    received = byte;
    lsr |= LSR_RECEIVED;
}

/**
 * @brief      The modem's lines : what the other end gives, or its own in loopback.
 */
static void _Modem(void) {
    uint8_t lines = MODEM_PRESENT;
    if (mcr & MCR_LOOP) lines = ((mcr & 2) << 3) | ((mcr & 1) << 5) | ((mcr & 4) << 4) | ((mcr & 8) << 4);
    uint8_t changed = (lines ^ msr) >> 4;
    if ((changed & 4) && (lines & 0x40)) changed &= ~4;                             // (The bell's is only as it stops.)
    msr = lines | (msr & 0x0F) | changed;
}

void RS2Reset(void) {
    ier = lcr = mcr = scratch = received = 0;
    divisor = 0;
    lsr = LSR_READY | LSR_ALL_SENT;
    msr = MODEM_PRESENT;
    readyInterrupt = isUsed = false;
    sendLeft = receiveLeft = 0;
    _Setup();
    _Update();
}

/**
 * @brief      Its ID, as the bays show them : 73, and bit 7 while it interrupts.
 */
uint8_t RS2ReadID(void) {
    return 0x73 | (_IsInterrupting() ? 0x80 : 0);
}

uint8_t RS2Read(uint16_t port) {
    if (port & 1) return 0xFF;
    uint8_t data = 0xFF;
    switch ((port >> 1) & 7) {
        case 0:
            if (lcr & LCR_DLAB) return divisor & 0xFF;
            data = received;lsr &= ~LSR_RECEIVED;
            break;
        case 1:
            return (lcr & LCR_DLAB) ? divisor >> 8 : ier;
        case 2:
            data = _Cause();
            if (data == 2) readyInterrupt = false;                                  // Being told is enough.
            break;
        case 3: return lcr;
        case 4: return mcr;
        case 5:
            data = lsr;lsr &= ~LSR_ERRORS;
            break;
        case 6:
            data = msr;msr &= 0xF0;
            break;
        case 7: return scratch;
    }
    _Update();
    return data;
}

void RS2Write(uint16_t port,uint8_t data) {
    if (port & 1) return;
    switch ((port >> 1) & 7) {
        case 0:
            if (lcr & LCR_DLAB) { divisor = (divisor & 0xFF00) | data;_Setup();return; }
            readyInterrupt = false;
            if (sendLeft <= 0) {                                                    // Nothing is going : straight out,
                shifting = data;sendLeft = bitsPerByte * LINES_PER_SECOND;          // so there is room for another.
                lsr &= ~LSR_ALL_SENT;
                readyInterrupt = true;
            } else {
                holding = data;lsr &= ~(LSR_READY | LSR_ALL_SENT);
            }
            break;
        case 1:
            if (lcr & LCR_DLAB) { divisor = (divisor & 0xFF) | (data << 8);_Setup();return; }
            if (!(ier & IER_READY) && (data & IER_READY) && (lsr & LSR_READY)) readyInterrupt = true;
            ier = data & 0x0F;
            break;
        case 3:
            lcr = data;_Setup();
            break;
        case 4:
            mcr = data & 0x1F;_Modem();
            break;
        case 7: scratch = data;break;
        default: break;
    }
    _Update();
}

/**
 * @brief      A scanline has passed : bytes go, and come.
 */
void RS2EndOfLine(void) {
    if (sendLeft > 0) {
        sendLeft -= baud;
        if (sendLeft <= 0) {                                                        // It has gone.
            if (mcr & MCR_LOOP) _Received(shifting); else COMUartWrite(shifting);
            if (!(lsr & LSR_READY)) {                                               // The next.
                shifting = holding;sendLeft += bitsPerByte * LINES_PER_SECOND;
                lsr |= LSR_READY;readyInterrupt = true;
            } else {
                lsr |= LSR_ALL_SENT;
            }
            _Update();
        }
    }
    if (!isUsed || (mcr & MCR_LOOP)) return;
    if (receiveLeft > 0) { receiveLeft -= baud;return; }
    if (lsr & LSR_RECEIVED) return;                                                 // (It waits in the board's buffer, rather than being lost.)
    const int byte = COMUartRead();
    if (byte < 0) { receiveLeft = LINES_PER_SECOND;return; }                        // Look again in a bit's time.
    receiveLeft += bitsPerByte * LINES_PER_SECOND;
    _Received(byte);
    _Update();
}
