#pragma once

// How sio1.cpp sets the port up, and why: mode, baud rate, interrupt and transfer sizes.

#include <stdint.h>

#include <psyqo/hardware/sio.hh>

#include "../sio1.hh"

namespace {

namespace SIObits = psyqo::Hardware::SIO;

// SIO1 MODE for 8N1 with baud reload factor MUL16:
//   bits 0-1 = 2  -> MUL16  (1 = MUL1, 0 would mean STOP on SIO1)
//   bits 2-3 = 3  -> 8 data bits
//   bit  4   = 0  -> parity disabled
//   bits 6-7 = 1  -> 1 stop bit
//
// MUL16, NOT MUL1, AND THIS IS NOT A TUNING CHOICE.
//
// The reload factor is the UART's OVERSAMPLING clock, and an asynchronous
// receiver cannot work without one. It has no clock line to lock to, so it finds
// the falling edge of the start bit and then counts half a bit period inward to
// sample each bit near its CENTRE, where it is furthest from either neighbour.
// With MUL16 it has 16 ticks per bit to do that with. With MUL1 it has one - no
// sub-bit resolution at all - so it samples at bit BOUNDARIES, and any jitter,
// any clock difference between the two ends, lands on the wrong side of an edge.
// The stop bit is then read as the wrong level, which the hardware reports as a
// framing error, and the byte is corrupt.
//
// MUL1 exists for SIO0, which is SYNCHRONOUS: it clocks the controller itself, so
// there is nothing to align to and oversampling would be meaningless. SIO1 is
// asynchronous. We had SIO0's clock mode on an asynchronous port.
//
// The signature of getting it wrong is framing errors far outnumbering overruns
// (roughly 8:1 when measured), which points at bit sampling rather than a slow
// handler. It is invisible on PCSX-Redux, which models bytes rather than bits and
// so has no sampling clock to get wrong at any mode or baud.
constexpr uint16_t c_mode8N1 = (2 << 0) | (3 << 2) | (1 << 6);  // 0x4E

// The SIO clock: BitsPerSecond = 33868800 / ((Reload*Factor) AND NOT 1).
constexpr uint32_t c_sioClock = 33868800u;

// With MUL16 the divider is Reload*16, so the reload is 16x smaller and no longer
// divides evenly - it must be ROUNDED, not truncated. At 57600 the exact value is
// 36.75: truncating to 36 gives 58800 (+2.08%), rounding to 37 gives 57210
// (-0.68%), three times closer. A UART tolerates roughly +/-3% total across both
// ends before framing errors start, so the difference is not academic.
constexpr uint32_t baudReload(uint32_t baud) {
    // Round to nearest rather than toward zero.
    return (c_sioClock + baud * 8u) / (baud * 16u);
}

// Actual line rate for a reload, including the hardware's "AND NOT 1".
constexpr uint32_t actualBaud(uint32_t baud) {
    uint32_t divider = (baudReload(baud) * 16u) & ~1u;
    return divider ? (c_sioClock / divider) : 0;
}

// Error in parts per thousand, so the assert below can be read at a glance.
constexpr uint32_t baudErrorPerMille(uint32_t want) {
    uint32_t got = actualBaud(want);
    uint32_t diff = got > want ? got - want : want - got;
    return (diff * 1000u) / want;
}

// RX IRQ threshold. CTRL bits 8-9 select an IRQ when the RX FIFO holds 1, 2, 4
// or 8 bytes.
//
// THE RULE: the threshold trades interrupt COUNT against FIFO HEADROOM, and both
// ends of that trade are fatal.
//
//   * Headroom is 8 - threshold, and it is the only thing absorbing interrupt
//     latency. A threshold of 8 leaves none: the next byte is lost unless the
//     dispatcher has already run, and under the retail BIOS it has not.
//   * A threshold of 1 maximises headroom and ruins the CPU instead. At the
//     ~6.7 KB/s a ten-player fan-out produces that is ~6700 BIOS event dispatches
//     a second, which measures out at about 4 frames per second.
//
// 4 satisfies both: 4 bytes of headroom at a quarter of the interrupt rate that
// broke the frame rate. drainRx() empties the whole FIFO per call, so the real
// rate is lower still.
//
// How the wrong values PRESENT, since neither looks like a serial fault:
//   threshold 8 -> small messages work, large ones never arrive. A 158-byte frame
//                  spans ~20 latency windows and must survive all of them; a
//                  20-byte frame spans 3. STAT_OE climbs.
//   threshold 1 -> nothing is lost and everything is slow. ~4 fps.
//
// The static_asserts below tie threshold, baud and dispatcher together so this
// cannot be tuned in isolation: headroom has to be counted in MICROSECONDS and
// weighed against the dispatcher, not in bytes.
//
// INVARIANT: this also depends on the masked drain in poll(). SIO1 has no idle or
// timeout interrupt, so the trailing (len mod 4) bytes of a burst never raise one
// and poll()'s drain is what collects them. It is LOAD-BEARING: delete it and this
// must go back to 0, or messages strand mid-frame in RxState::Crc forever.
constexpr uint16_t c_rxIrqThreshold = 2;  // 0=1 byte, 1=2, 2=4, 3=8

// Bytes of FIFO left free when the interrupt fires. Asserted rather than
// commented because the relationship, not the number, is what keeps being lost.
constexpr uint16_t c_rxFifoDepth = 8;
constexpr uint16_t c_rxIrqLevel = (c_rxIrqThreshold == 0)   ? 1
                                  : (c_rxIrqThreshold == 1) ? 2
                                  : (c_rxIrqThreshold == 2) ? 4
                                                            : 8;
// Headroom in MICROSECONDS, the unit that matters: it has to outlast the retail
// BIOS's interrupt blackout. Counted in bytes instead, a threshold of 8 at 115200
// looks reasonable and leaves ~0us of usable slack.
constexpr uint32_t c_rxHeadroomBytes = c_rxFifoDepth - c_rxIrqLevel;
constexpr uint32_t c_bitsPerByte = 10;  // 8N1: start + 8 data + stop
constexpr uint32_t c_rxHeadroomMicros =
    (c_rxHeadroomBytes * c_bitsPerByte * 1000000u) / psxsplash::Sio1::c_defaultBaud;

// How much headroom is ENOUGH depends on who dispatches the interrupt, which is
// the whole reason to take the kernel over. Under psyqo the handler is a direct
// assembly dispatch; under the BIOS it walks an event table with interrupts off.
constexpr uint32_t c_requiredHeadroomMicros = psxsplash::c_takeOverKernel ? 150 : 600;

static_assert(c_rxHeadroomMicros >= c_requiredHeadroomMicros,
              "RX FIFO headroom is too small for the interrupt dispatcher in use. Bytes "
              "will be dropped mid-frame, and it fails DECEPTIVELY: short frames span few "
              "blackout windows and keep working, so joins and small messages succeed "
              "while every long message is corrupted and retransmitted "
              "forever -- which looks like a game bug, not a link bug. Fix by LOWERING "
              "Sio1::c_defaultBaud, lowering c_rxIrqThreshold, or taking over the kernel "
              "(c_takeOverKernel) so the dispatcher stops being the bottleneck.");
static_assert(c_rxIrqLevel >= 2,
              "An RX IRQ threshold of 1 byte costs one BIOS event dispatch per byte, "
              "which at full rate measured out as a console running at 4 fps");

// The default baud must be one this hardware can actually generate accurately.
//
// A UART has roughly 3% of total budget across BOTH ends before the receiver's
// mid-bit sample drifts far enough to misread a stop bit, and the PC end is not
// necessarily exact either. 15 per mille keeps our half of that comfortably
// small. This is asserted rather than assumed because the failure is invisible in
// every emulator -- Redux models bytes, not bits, so it cannot reproduce a
// sampling error no matter how wrong the divider is.
static_assert(baudErrorPerMille(psxsplash::Sio1::c_defaultBaud) <= 15,
              "c_defaultBaud cannot be generated accurately enough by the SIO1 baud "
              "divider. The line rate will be off by more than 1.5%, which eats most of "
              "a UART's error budget on its own and shows up as framing errors that look "
              "exactly like a bad cable. Pick a baud whose divider lands closer.");
constexpr uint16_t c_rxIrqModeShift = 8;

// Bytes poll() will push per frame. THE UNIT IS BYTES, NOT SPIN ITERATIONS.
//
// Sending a byte costs something on both targets, but a different something, and
// bytes are the only unit they have in common:
//
//   REAL HARDWARE  a byte-time of wire (~174us at 57600), spent busy-waiting on
//                  the 2-byte FIFO. 48 bytes is ~8.3ms of a 33ms frame.
//
//   PCSX-REDUX     no wire time at all, but SIO1::writeData8 does a protobuf
//                  encode, two heap allocations, two lock-free queue pushes and
//                  two uv_async_send syscalls PER BYTE, synchronously on the
//                  thread emulating the CPU. Dearer than the PlayStation's UART.
//
// So this bounds host CPU on the emulator and wire time on hardware. Expressing it
// as a spin allowance instead removes the bound on Redux entirely, because a byte
// the transmitter accepts immediately consumes no spin - the pump then drains the
// whole 1 KiB ring every frame at ~20x the per-byte cost above.
//
// STAT_TXRDY CANNOT BE USED TO DISCOVER THIS. Redux sets it at reset and never
// clears it, so the emulator always reports ready. Readiness describes pacing,
// never cost. See pumpTx().
constexpr uint32_t c_txPollBytes = 48;

// The budget is spent PER FRAME but the demand it covers is WALL-CLOCK: the
// snapshot cadence is 30Hz by design (c_snapshotIntervalDt), decoupled from frame
// rate so a struggling renderer does not also desync the network. The margin
// between the two is the safety story - too little, and a frame-rate dip becomes a
// permanent outbound deficit with the ring growing until snapshots stop entirely.
constexpr uint32_t c_snapshotFramesPerSecond = 30;
constexpr uint32_t c_snapshotBytesPerSend = 35 + 11;  // one snapshot plus one ack
constexpr uint32_t c_wallClockDemandPerSecond = c_snapshotFramesPerSecond * c_snapshotBytesPerSend;

static_assert(c_txPollBytes * c_snapshotFramesPerSecond > c_wallClockDemandPerSecond,
              "The per-frame TX budget cannot carry the wall-clock send demand. Outbound "
              "bandwidth is then a function of frame rate while demand is not, so any dip puts "
              "the link into a deficit it never recovers from. Raise c_txPollBytes (costs host "
              "CPU on the emulator and wire time on hardware) or lower the demand -- shrinking "
              "the snapshot is the cheap direction and helps both targets at once.");

// Timeout for a single wait, after which the transmitter is presumed stalled and
// the pump gives up for this frame. Generous -- roughly two byte-times -- so a
// healthy UART never trips it.
constexpr uint32_t c_txSpinLimit = 4000;

// Consecutive interrupts that drain ZERO bytes, beyond which the handler is
// presumed to be running away and RX is demoted to polling.
//
// COUNTED THIS WAY BECAUSE THE OBVIOUS WAY IS WRONG, AND IT COST A CONSOLE
// MID-GAME. This was "RX interrupts between two poll() calls > 2048", justified
// like so: the wire carries 5760 B/s and the handler drains at least 4 bytes per
// entry, so no more than ~1440 interrupts can happen in a second, and reaching
// 2048 between two polls "requires either a poll gap beyond a second - a console
// already dead by any measure - or a handler re-entering without doing work".
//
// A POLL GAP BEYOND A SECOND IS A SCENE LOAD. poll() is reached from
// SceneManager::GameTick, and processPendingSceneLoad() -> loadScene() blocks that
// loop for SECONDS reading the disc, resetting the Lua VM and uploading VRAM,
// while the SIO1 interrupt keeps firing on inbound traffic the whole time (the
// server keeps sending for PEER_TIMEOUT_SECONDS = 20). The first poll() after the
// load then saw thousands of interrupts and demoted a perfectly healthy link.
//
// The demotion was permanent and catastrophic: polled RX drains eight bytes per
// frame, ~240 B/s against a link carrying 5760, so the console received ~4% of
// what was sent. rearmRx() early-returns unless the mode is Interrupt, so the
// safety net switched itself off too. Symptom: a game that plays, then "SLOW LINK"
// as the inbound queue grows past a second of delay, then a console that renders
// but never advances. Lobby -> game -> lobby -> game, dead in the second game.
//
// So measure the PATHOLOGY, not a proxy for it. A runaway is the handler
// re-entering without making progress - that is what takes the CPU and never gives
// it back. A scene load produces thousands of PRODUCTIVE entries, every one of
// which drains bytes; a runaway produces an unbroken run of empty ones. Counting
// consecutive zero-work entries has no time term and no poll term at all, so no
// length of gap can trip it.
//
// 256 is far past noise (an error reset can produce a couple) and is reached in
// well under a millisecond by a true runaway, which is what matters: the check now
// lives in the handler, because a handler that never returns is precisely the case
// where waiting for poll() to notice cannot work.
constexpr uint32_t c_idleIrqStormLimit = 256;

// Nothing acts on this count. See Sio1::noteRunaway() for why the driver no longer
// switches its own receive path off, and why an RX-only storm is bounded by the
// wire rather than by a threshold in software.

// Bytes drainRx() will take in one visit before concluding the RX flag is STUCK.
//
// THIS IS A WEDGE DETECTOR, NOT A RATE LIMIT, and confusing the two broke the
// emulator completely. It was "twice the 8-byte FIFO" = 16, reasoned from "a
// legitimate burst cannot exceed the FIFO". That is true in RxMode::Interrupt,
// where drainRx() runs per IRQ. It is false in RxMode::Polled, where drainRx()
// runs ONCE PER FRAME and must carry everything that arrived during the whole
// frame -- so 16 became a hard inbound ceiling of 16 bytes/frame, about 480 B/s at
// 30fps, against a fan-out of 3-6 KB/s. Under PCSX-Redux, which is always Polled,
// the console could not physically receive a long reliable message or a position update. It
// presented as "the emulators never get player updates" while the serial console,
// on Interrupt mode and a slower wire, worked.
//
// The correct bound is the only one that holds in BOTH modes: you can never
// usefully read more bytes in one visit than the ring can hold. Past that, either
// the ring is full and we are discarding anyway, or STAT_RXRDY is stuck -- which is
// exactly the condition worth detecting. Normal operation never approaches it,
// because the loop exits the moment RXRDY clears (after <=8 bytes on hardware).
//
// Derived from the ring so it cannot drift out of step with it.
constexpr uint32_t c_rxDrainLimit = psxsplash::Sio1::c_rxRingSize;

static_assert(c_rxDrainLimit > c_rxFifoDepth * 8,
              "c_rxDrainLimit has been sized to the hardware FIFO again. It is a STUCK-FLAG "
              "detector, not a rate limit: in RxMode::Polled this loop runs once per frame and "
              "carries the whole frame's inbound traffic, so a FIFO-sized bound silently becomes "
              "a receive ceiling. At 16 bytes that was ~480 B/s against a 3-6 KB/s fan-out, and "
              "the emulator could not receive a long message or a position update at all. Size it "
              "from the RING, which is the only quantity that bounds a useful drain in both "
              "modes.");

// Retail-kernel BIOS event for IRQ8 (SIO). This is the route whenever the
// kernel is left with the BIOS, which it is while c_takeOverKernel is false:
// queueIRQHandler() hard-asserts on `s_tookOverKernel`, so it is only usable
// after a takeover. Class ids are from psx-spx "kernelbios.md":
// F000000Bh is IRQ8/SIO.
constexpr uint32_t c_eventClassSio = 0xF000000Bu;

// Spec 1000h, NOT EvSpINT (0002h).
//
// This one constant is why no real PlayStation ever got past "CONNECTING TO
// SERVER". The retail BIOS's default IRQ handler delivers hardware interrupts as
// (class, spec) = (F000000Bh, 1000h) - psx-spx "Default IRQ Handler Events" lists
// the spec for every IRQ as 1000h. DeliverEvent matches on the PAIR, so an event
// opened with 0002h never matches and the callback is never invoked.
//
// EvSpINT is a real constant, just from the event-spec table rather than the IRQ
// dispatcher's, which is what made the mistake plausible. Every other openEvent
// in this tree passes 1000h (psyqo kernel.cpp, cdrom-device.cpp, memory-card.cpp)
// - sio1 was the only exception.
//
// The consequences were both fatal and mutually masking: drainRx() is only called
// from this handler in Interrupt mode, so RX was dead; and the IRQ was never
// acknowledged, so with IRQ8 unmasked the CPU re-entered the exception vector
// forever (cop0r13.bit10 is not a latch - it re-asserts while I_STAT & I_MASK is
// non-zero). The console froze on whatever frame was last drawn, which is exactly
// why the screen sat on "connecting" and no diagnostic ever appeared.
constexpr uint32_t c_eventSpecHwIrq = 0x1000u;
constexpr uint32_t c_eventModeCallback = 0x1000u;   // EvMdINTR - invoke the handler

}  // namespace
