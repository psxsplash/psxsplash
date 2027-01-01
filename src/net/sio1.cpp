#include "sio1.hh"

#include "../core/irqack.hh"
#include "sio1config.hh"

#include <common/hardware/pcsxhw.h>
#include <common/syscalls/syscalls.h>
#include <psyqo/hardware/cpu.hh>
#include <psyqo/hardware/hwregs.hh>
#include <psyqo/hardware/sio.hh>
#include <psyqo/kernel.hh>

namespace {

using psyqo::Hardware::Register;
using psyqo::Hardware::WriteQueue;

// SIO1 registers. Offsets are relative to the I/O base 0x1F801000 (see
// hwregs.hh); SIO1 sits exactly 0x10 above SIO0. The bit meanings in the
// Control/Status enums from psyqo/hardware/sio.hh already describe SIO1
// (overrun/framing/CTS bits and all), so we reuse those enums directly.
Register<0x0050, uint8_t, WriteQueue::Bypass> Data;
Register<0x0054, uint32_t, WriteQueue::Bypass> Stat;
Register<0x0058, uint16_t, WriteQueue::Bypass> Mode;
Register<0x005a, uint16_t, WriteQueue::Bypass> Ctrl;
Register<0x005e, uint16_t, WriteQueue::Bypass> Baud;

}  // namespace

namespace psxsplash {
// Definition of the singleton storage. As a static member it can reach the
// private constructor; constructed at static-init like PSYQo's own globals.
Sio1 Sio1::s_instance;
}  // namespace psxsplash

namespace psxsplash {

Sio1& Sio1::Get() { return s_instance; }

void Sio1::init(uint32_t baud, RxMode rxMode) {
    // Internal reset: clears the SIO1 block and its FIFOs.
    Ctrl = SIObits::Control::CTRL_IR;
    Ctrl = 0;

    Mode = c_mode8N1;

    // MUL16, so the divider is Reload*16 and the reload must be ROUNDED - see
    // baudReload(). Truncating here is a 2% error where rounding is 0.7%, and a
    // UART only has about 3% to spend across both ends.
    uint32_t reload = baud ? baudReload(baud) : 1;
    if (reload == 0) reload = 1;
    if (reload > 0xFFFF) reload = 0xFFFF;
    Baud = static_cast<uint16_t>(reload);
    m_baud = baud;

    // Resolve Auto. The two targets want opposite settings - Redux corrupts its
    // own receive buffer if we enable the RX IRQ, real hardware silently drops
    // ~96% of a burst if we don't - so guessing wrong is expensive either way.
    // pcsx_present() reads the 'PCSX' magic the emulator exposes at 0x1f802080,
    // which is the same signal the PCdrv file loader already relies on.
    if (rxMode == RxMode::Auto) {
        rxMode = pcsx_present() ? RxMode::Polled : RxMode::Interrupt;
    }
    m_rxMode = rxMode;

    // Enable transmit and receive; assert the DTR/RTS handshake outputs so a
    // real link-cable peer (which may gate on them) sees us as ready. RTS is
    // also load-bearing for the emulator: PCSX-Redux's Protobuf path drops
    // inbound data unless CR_RTS is set (sio1.cc: processMessage).
    // Cached because CTRL cannot be read back for a value: bit 4 is a write-only
    // strobe, so `Ctrl = Ctrl | ACK` re-writes whatever the read returned. Every
    // write goes through m_ctrl, and the TX IRQ bit is toggled in it at runtime.
    m_ctrl = SIObits::Control::CTRL_TXEN | SIObits::Control::CTRL_RXE | SIObits::Control::CTRL_DTR |
             SIObits::Control::CTRL_RTS;

    if (rxMode == RxMode::Interrupt) {
        m_ctrl |= SIObits::Control::CTRL_RXIRQEN | (c_rxIrqThreshold << c_rxIrqModeShift);
        // CTRL_TXIRQEN is NEVER set. It is level-triggered on "FIFO has room",
        // which at this baud re-asserts faster than the BIOS can dispatch, so the
        // console never leaves the exception vector. See pumpTx().
    }
    Ctrl = m_ctrl;

    m_rx.clear();
    m_tx.clear();

    m_idleIrqRun = 0;

    if (rxMode == RxMode::Interrupt) {
        installIrqHandler();
        psyqo::Hardware::CPU::IMask.set(psyqo::Hardware::CPU::IRQ::SIO);
    } else {
        // Leave IRQ8 masked. Beyond saving the interrupt, this is what keeps the
        // emulator's destructive ">8 bytes -> reset the whole fifo" branch from
        // ever running: without CTRL_RXIRQEN nothing schedules SIO1::interrupt().
        psyqo::Hardware::CPU::IMask.clear(psyqo::Hardware::CPU::IRQ::SIO);
    }

    m_initialized = true;
}

void Sio1::installIrqHandler() {
    // The BIOS event is opened once for the lifetime of the process. psyqo's
    // openEvent allocates an internal slot with no way to free it, and re-opening
    // on every init() (which runs per Net.Connect()) would leak a slot each time.
    if (m_irqInstalled) return;

    if (psyqo::Kernel::isKernelTakenOver()) {
        // The fast path, and the reason to take the kernel over at all: psyqo's
        // exception handler dispatches straight to this from a per-IRQ table,
        // instead of the BIOS walking its event list with interrupts disabled.
        // That blackout is what was overrunning the 8-byte RX FIFO - see
        // c_takeOverKernel. Kernel::IRQ::SIO is IRQ8, the same line.
        psyqo::Kernel::queueIRQHandler(psyqo::Kernel::IRQ::SIO, []() { Sio1::Get().handleRxIrq(); });
    } else {
        // BIOS path, taken while c_takeOverKernel is false. Works, but with
        // the latency that made long frames unreliable at 115200, which is why
        // c_defaultBaud is lower.
        uint32_t event = psyqo::Kernel::openEvent(c_eventClassSio, c_eventSpecHwIrq, c_eventModeCallback,
                                                  []() { Sio1::Get().handleRxIrq(); });
        syscall_enableEvent(event);
    }
    m_irqInstalled = true;
}

void Sio1::handleRxIrq() {
    m_rxIrqs++;

    // Runaway detection lives HERE, not in poll(). A handler that re-asserts
    // faster than it returns never lets poll() run again, so a detector poll()
    // owns is one the failure disables. See c_idleIrqStormLimit.
    //
    // PROGRESS IS BYTES TAKEN OFF THE HARDWARE FIFO, NOT BYTES THE RING ACCEPTED,
    // and the difference is not academic - reading m_bytesRx alone here demoted a
    // console within ten seconds of gameplay. drainRx() increments m_bytesRx only
    // on a successful m_rx.push() and m_rxOverflow otherwise, so once the ring is
    // full every interrupt looks like it did nothing. The ring fills during exactly
    // the event this detector must tolerate: a scene load, where nothing drains it
    // for seconds. That reintroduced the false demotion through a different door
    // and hit it SOONER, because the 4 KiB ring fills in ~1024 interrupts where the
    // old count needed 2048.
    //
    // The sum is the right signal because the pathology is an EMPTY FIFO: a
    // runaway re-enters with nothing to read. A byte read and then dropped is still
    // a byte the handler was right to be woken for.
    const uint32_t before = m_bytesRx + m_rxOverflow;
    drainRx();
    if (m_bytesRx + m_rxOverflow == before) {
        if (++m_idleIrqRun >= c_idleIrqStormLimit) noteRunaway();
    } else {
        m_idleIrqRun = 0;  // progress: whatever this was, it was not a runaway
    }

    // TX is serviced here too: IRQ8 is shared, and pumping from the handler is
    // what lets the ring drain at wire speed. Doing it only from poll() capped the
    // console at two bytes per frame.
    pumpTx();

    // Acknowledge. psx-spx ("Interrupt Acknowledge Notes") is explicit about the
    // order: reset I_STAT.8 FIRST, then set CTRL.4 - doing it the other way round
    // can miss an IRQ that arrives in between.
    //
    // ackIrq(), NOT IReg.clear(). The comment here used to say clear() "writes 0 to
    // the SIO bit and 1s elsewhere, leaving other sources up" - which is what it
    // INTENDS and not what it does. It is a read-modify-write, so it writes back
    // whatever it read, and any bit not yet pending at read time is written as 0,
    // i.e. acknowledged. At ~1440 interrupts a second this was a steady source of
    // destroyed CD-ROM completions. See irqack.hh.
    ackIrq(psyqo::Hardware::CPU::IRQ::SIO);
    Ctrl = m_ctrl | SIObits::Control::CTRL_ERRRES;  // CTRL.4 doubles as the SIO IRQ ack
}

// Producer side of m_rx. Runs on the main thread in RxMode::Polled and from the
// SIO IRQ in RxMode::Interrupt - never both, since poll() skips it when
// interrupts own the FIFO. That single-producer guarantee is what makes the
// lock-free RingBuffer safe here (see ringbuffer.hh): read() is the only
// consumer and always runs on the main thread. The stats counters below are
// plain increments and can race benignly with resetStats(); they are
// diagnostics, never control flow.
void Sio1::drainRx() {
    // Clear any error condition first, or the RX path can wedge.
    //
    // THE THREE ERRORS ARE COUNTED SEPARATELY because they are unrelated faults
    // with opposite fixes, and one lumped counter labelled "OVERRUN" reports a
    // diagnosis rather than a measurement:
    //
    //   OE (overrun)  the 8-byte FIFO filled before we drained it. Ours: interrupt
    //                 latency, or a blackout elsewhere in the system. Fix with
    //                 headroom - lower baud, lower threshold.
    //   FE (framing)  a stop bit arrived where it should not have. Not latency at
    //                 all: the two ends disagree about bit timing, or the signal is
    //                 marginal. Cable, adapter, grounding, or a baud the peer only
    //                 approximates. Worsens with baud, which is also how a latency
    //                 problem looks - hence the split.
    //   PE (parity)   should be impossible, since c_mode8N1 disables parity. Any
    //                 non-zero value means MODE is not what this driver thinks.
    uint32_t stat = Stat;
    if (stat & (SIObits::Status::STAT_OE | SIObits::Status::STAT_FE | SIObits::Status::STAT_PE)) {
        if (stat & SIObits::Status::STAT_OE) m_rxOverrunErrors++;
        if (stat & SIObits::Status::STAT_FE) m_rxFramingErrors++;
        if (stat & SIObits::Status::STAT_PE) m_rxParityErrors++;
        m_serialErrors++;
        Ctrl = m_ctrl | SIObits::Control::CTRL_ERRRES;
    }

    // BOUNDED. Never spin on a hardware flag in an interrupt handler without a
    // limit: an overrun can leave STAT_RXRDY asserted, and an unbounded loop then
    // takes the CPU and never returns it. The console freezes on the last drawn
    // frame with no way to report what happened.
    //
    // The bound is the RING size, not the FIFO size - see c_rxDrainLimit. In Polled
    // mode this loop carries a whole frame's inbound traffic, so a guard sized to
    // the hardware FIFO becomes a receive rate limit instead of a wedge detector.
    uint32_t guard = c_rxDrainLimit;
    while ((Stat & SIObits::Status::STAT_RXRDY) && guard--) {
        uint8_t b = Data;
        if (m_rx.push(b)) {
            m_bytesRx++;
        } else {
            m_rxOverflow++;  // ring full: drop the byte, keep the link alive
        }
    }
    if (Stat & SIObits::Status::STAT_RXRDY) {
        // Still claiming data after twice the FIFO depth. Force an error reset and
        // count it; a wedged receiver is worth reporting rather than hanging on.
        m_rxDrainOverruns++;
        Ctrl = m_ctrl | SIObits::Control::CTRL_ERRRES;
    }

    // Sampled once per drain rather than per byte: the peak is what matters and
    // this runs in the ISR. Reaching the ring size means loss has already begun;
    // watching it climb toward it is the warning that rxOverflows() cannot give.
    uint32_t depth = m_rx.size();
    if (depth > m_rxHighWater) m_rxHighWater = depth;
}

// Consumer side of m_tx. Like drainRx, this must have exactly ONE caller at a
// time: poll() and kickTx() mask IRQ8 around it so it cannot race the handler.
//
// Writes at most TWO bytes per call - SIO1's transmit path is a holding register
// plus a shift register, so STAT_TXRDY clears after two and stays clear until one
// is clocked out. It does NOT wait; see pumpTxBlocking for the caller that does.
//
// THE TX INTERRUPT IS DELIBERATELY NOT USED. SIO1 raises it on a LEVEL ("the FIFO
// has room"), and with a 2-byte FIFO at 57600 that level re-asserts ~174us after
// each byte begins shifting - while the retail BIOS needs longer than that just to
// dispatch the handler. The next interrupt is therefore already pending before the
// previous one returns, and the CPU never leaves the exception vector while
// anything is queued. Enabling it froze a real console: sprite animation stopped,
// the player would not move, and RX overruns climbed to 433 because the CPU was
// trapped in TX interrupts instead of draining the RX FIFO.
//
// So TX is driven from two places that cost no interrupts of their own:
//   - handleRxIrq(), which is already running. Inbound traffic generates hundreds
//     of interrupts a second and each can carry two outbound bytes, so TX capacity
//     comes free exactly when it is needed most (talking while being talked to).
//   - poll(), once per frame, which will WAIT for the FIFO (pumpTxBlocking) so a
//     quiet inbound link cannot starve the outbound one.
//
// STAT_TXRDY IS NOT A COST SIGNAL, and must never be used as one. Under PCSX-Redux
// it is set at reset and never cleared again -- SR_TXRDY|SR_TXRDY2 are written in
// exactly two places, SIO1::reset() and the CR_RESET branch of writeCtrl16
// (pcsx-redux/src/core/sio1.h:89, sio1.cc:275) -- so the emulator always reports
// ready. That is true and it is also misleading: sending is still expensive there,
// just not WIRE-paced (see c_txPollBytes for what each byte actually costs Redux).
//
// Reading "always ready" as "free" is what removed the per-frame byte budget and
// made the emulator unusable. A transport can be instantly ready and still cost
// dearly to feed; readiness describes pacing, never cost.
void Sio1::pumpTx() {
    uint8_t b;
    uint32_t depth = m_tx.size();
    if (depth > m_txHighWater) m_txHighWater = depth;
    // Enter the body only when the TX FIFO can accept a byte AND we have one to
    // send. The short-circuit guarantees we never pop a byte we can't write.
    while ((Stat & SIObits::Status::STAT_TXRDY) && m_tx.pop(b)) {
        Data = b;
        m_bytesTx++;
    }
}

// Push up to c_txPollBytes, waiting for the FIFO between them. See c_txPollBytes
// for why the budget is counted in bytes, and what removing it broke.
//
// Waiting is cheaper than interrupting here, which is the whole point. A wait costs
// one byte of wire time (~174us at 57600) and nothing else; an interrupt costs that
// PLUS a BIOS dispatch, which on this machine is the larger of the two. The budget
// is bounded, so the worst case stays arithmetic rather than a possibility.
//
// CALLERS MASK IRQ8 AROUND THIS (see poll()), so the RX interrupt cannot run for
// the duration. An earlier version of this comment claimed the opposite -- "it
// does not block interrupts, RX is still serviced throughout" -- and that false
// reassurance is why a transmit path was allowed to sit with receive disabled for
// 8ms a frame, shredding the 8-byte RX FIFO, for as long as it did. RX is serviced
// here only because the spin below explicitly drains it.
void Sio1::pumpTxBlocking() {
    uint8_t b;
    uint32_t depth = m_tx.size();
    if (depth > m_txHighWater) m_txHighWater = depth;

    for (uint32_t sent = 0; sent < c_txPollBytes; ++sent) {
        if (m_tx.empty()) return;
        // Bounded wait for room. Giving up is correct: the rest goes next frame,
        // where an unbounded spin would hand a stalled UART the whole console.
        //
        // SERVICE RX WHILE WAITING. Not an optimisation: without it this loop
        // destroys inbound traffic.
        //
        // poll() masks IRQ8 around this call, because popping m_tx and writing DATA
        // must not race the interrupt handler doing the same. That is correct, but
        // it disables the RX interrupt for the whole wait - up to 48 bytes of wire
        // time, ~8.3ms at 57600. Inbound bytes keep arriving every ~174us into an
        // 8-byte FIFO, which therefore fills in 1.4ms; everything after that is
        // lost. Roughly forty bytes a frame, destroyed by the transmit path.
        //
        // Draining here is race-free precisely BECAUSE we are masked: this thread
        // owns the FIFO for the duration, so nothing else can service it. An idle
        // drainRx() is two register reads, against a byte-time already being spent.
        uint32_t spin = c_txSpinLimit;
        while (!(Stat & SIObits::Status::STAT_TXRDY) && spin) {
            drainRx();
            --spin;
        }
        if (!(Stat & SIObits::Status::STAT_TXRDY)) {
            m_txSpinTimeouts++;
            return;
        }
        if (!m_tx.pop(b)) return;
        Data = b;
        m_bytesTx++;
    }
}

// See the declaration in sio1.hh for the whole mechanism: an unrelated driver's
// read-modify-write on I_STAT can acknowledge our pending interrupt, and because
// SIO_STAT.9 is sticky while I_STAT.8 is edge-triggered, nothing ever re-raises it.
//
// The order below is the one psx-spx prescribes and it is NOT interchangeable:
// I_STAT first, then the I/O port. Doing it the other way round can lose an
// interrupt that arrives in between, which is the very failure this exists to undo.
void Sio1::rearmRxLocked() {
    // Anything still in the FIFO is proof the interrupt did not do its job: at the
    // configured threshold the handler should already have taken it. Sampled BEFORE
    // the drain, because the drain is what removes the evidence.
    const bool stranded = (Stat & SIObits::Status::STAT_RXRDY) != 0;

    drainRx();

    // ackIrq(), NOT IReg.clear(), and THIS site is the dangerous one. It runs on the
    // MAIN THREAD with interrupts live - once from poll() and once from each of the
    // pad-poll bookends, so about three times a frame - and only IRQ8 is masked.
    // Masking IRQ8 stops IRQ8 being DISPATCHED; it does nothing to stop the CD-ROM
    // setting its own I_STAT bit in the middle of a read-modify-write. Every one of
    // those windows could swallow a CD-ROM completion, and a psyqo CDRomDevice
    // operation whose IRQ never arrives never finishes. See irqack.hh.
    ackIrq(psyqo::Hardware::CPU::IRQ::SIO);
    Ctrl = m_ctrl | SIObits::Control::CTRL_ERRRES;

    // Counted after the fact rather than gated on: the re-arm is unconditional and
    // costs one register write, so there is nothing to be saved by testing first -
    // and a test would only add another window in which the state could change.
    if (stranded) m_rxRevivals++;
}

void Sio1::rearmRx() {
    if (!m_initialized || m_rxMode != RxMode::Interrupt) return;

    // MASKED, for the same reason poll()'s drain is: drainRx() is the producer for
    // m_rx and the only reader of the hardware FIFO, and the interrupt handler does
    // both of those too. Two producers on a single-producer ring is corruption, not
    // a slow path. Callers already inside poll()'s masked region use
    // rearmRxLocked() directly instead, so the mask is never nested.
    //
    // Note this does NOT pump TX. An earlier version of the pad bracket called
    // poll() here, which drags in pumpTxBlocking and its 48-byte, up-to-8.3ms
    // budget - a second full transmit pass per frame, from inside GPU::flip. This
    // is two register reads and a drain.
    psyqo::Hardware::CPU::IMask.clear(psyqo::Hardware::CPU::IRQ::SIO);
    rearmRxLocked();
    psyqo::Hardware::CPU::IMask.set(psyqo::Hardware::CPU::IRQ::SIO);
}

void Sio1::poll() {
    if (!m_initialized) return;

    // Reaching here is proof the console is not trapped in the exception vector, so
    // the zero-work run starts over. A runaway is defined by the main loop never
    // running again; if poll() is executing there is nothing to report, whatever the
    // counters happen to say.
    m_idleIrqRun = 0;

    if (m_rxMode == RxMode::Polled) {
        drainRx();
    } else {
        // REQUIRED, not optional - see c_rxIrqThreshold. With a threshold of 8
        // the trailing (len mod 8) bytes of a burst never raise an interrupt, and
        // this is the only thing that comes back for them. Removing it strands the
        // end of every message that is not a multiple of 8 bytes long.
        //
        // In Interrupt mode the IRQ owns the RX FIFO, and draining from here would
        // race the handler for the same hardware register - so this masks IRQ8 for
        // the duration, making the drain mutually exclusive with the handler
        // rather than concurrent with it.
        //
        // It doubles as the failure floor: when the IRQ silently never fired (see
        // the event-spec note above), NOTHING drained RX and the console hung with
        // no diagnostic. With this, any future interrupt problem degrades to
        // polled behaviour - slower, and lossy across long stalls, but alive and
        // debuggable.
        //
        // The TX pump is inside the mask for the same reason: it pops m_tx and
        // writes DATA, both of which the handler also does. Two consumers on a
        // single-consumer ring is corruption, not a slow path.
        //
        // No storm check here any more: the handler demotes itself the moment it
        // detects a runaway (see c_idleIrqStormLimit), because a handler that never
        // returns is exactly the case where a check owned by poll() never runs.
        psyqo::Hardware::CPU::IMask.clear(psyqo::Hardware::CPU::IRQ::SIO);
        drainRx();
        pumpTxBlocking();
        // The outer safety net. It re-creates the interrupt's edge, which is the
        // only way back once an unrelated driver's I_STAT read-modify-write has
        // acknowledged our pending IRQ - see rearmRx() for why that is permanent
        // without it. The tight net is in Controls::ShieldPadPollEnd, immediately
        // after the code that causes it; this one catches everything else, and
        // costs one register write a frame.
        //
        // The _locked form because IRQ8 is already masked here; the public one
        // would restore the mask early and leave the pump below unprotected.
        rearmRxLocked();
        psyqo::Hardware::CPU::IMask.set(psyqo::Hardware::CPU::IRQ::SIO);
        return;
    }
    pumpTxBlocking();
}

// THE DRIVER NO LONGER SWITCHES ITS OWN RECEIVE PATH OFF. This records a runaway
// so it is visible on screen; it changes nothing.
//
// There used to be a demotion here: past a threshold, disable CTRL_RXIRQEN and fall
// back to polled RX, described as a last-resort guarantee that the serial driver
// could never hang the console. It shipped two false positives with catastrophic
// effect, because polled RX ON REAL HARDWARE IS NOT A DEGRADED LINK, IT IS A DEAD
// ONE: it drains the 8-byte FIFO once per frame, ~240 B/s against a wire carrying
// 5760, so the console receives about 4% of what is sent and every long message is
// destroyed. There is no console on which demoting is the better outcome, which
// makes "when should it trip" the wrong question - the honest answer is never.
//
// AND THE STORM IT GUARDED AGAINST CANNOT HAPPEN. It was written for the TX
// interrupt, which genuinely did trap the CPU in the exception vector - and
// CTRL_TXIRQEN has not been set since; the only mention of it in this file is the
// comment in init() saying it never will be. What remains is RX, and RX is bounded
// by the WIRE: at 57600 the link delivers 5760 B/s and the handler drains at least
// c_rxIrqLevel bytes per entry, so the hardware itself caps this at ~1440
// interrupts a second no matter what happens in software. At the retail BIOS's
// dispatch cost that is under a fifth of the CPU. It physically cannot take the
// machine.
//
// The two things that CAN wedge the receiver are handled where they occur, without
// a mode switch: drainRx()'s loop is bounded by c_rxDrainLimit and force-resets a
// stuck STAT_RXRDY (m_rxDrainOverruns), and the handler acknowledges on every entry
// so a pending IRQ is always cleared.
//
// This follows the same rule that fixed the snapshot queue in netlink.hh: remove
// the mechanism rather than tune the threshold, so there is no value of any
// constant that brings the bug back.
//
// CALLED FROM THE INTERRUPT HANDLER. IRQ8 is not running concurrently with itself,
// so the counter needs no protection.
void Sio1::noteRunaway() {
    m_irqStorms++;
    m_idleIrqRun = 0;
}

// Give the TX engine a nudge after queueing, so a short message does not sit in
// the ring until the next frame. Non-blocking: this runs from the game's send
// path, which must not be charged a byte of wire time.
void Sio1::kickTx() {
    if (!m_initialized) return;
    if (m_rxMode == RxMode::Interrupt) {
        psyqo::Hardware::CPU::IMask.clear(psyqo::Hardware::CPU::IRQ::SIO);
        pumpTx();
        psyqo::Hardware::CPU::IMask.set(psyqo::Hardware::CPU::IRQ::SIO);
    } else {
        pumpTx();
    }
}

uint32_t Sio1::read(uint8_t* dst, uint32_t max) {
    uint32_t n = 0;
    uint8_t b;
    while (n < max && m_rx.pop(b)) {
        dst[n++] = b;
    }
    return n;
}

uint32_t Sio1::write(const uint8_t* src, uint32_t len) {
    uint32_t n = 0;
    while (n < len && m_tx.push(src[n])) {
        n++;
    }
    kickTx();  // opportunistic immediate flush so short messages leave promptly
    return n;
}

bool Sio1::writeAll(const uint8_t* src, uint32_t len) {
    // All or nothing. A partial write is WORSE than a refused one: the prefix is
    // still transmitted, so the peer reads a length header that runs off the end
    // of the truncated frame, consumes the START of the next frame as this one's
    // payload, fails CRC, and resyncs - one overflow destroys TWO frames.
    //
    // The caller can retry a refusal. Nobody can un-send half a packet.
    if (m_tx.space() < len) {
        m_txRejected++;
        kickTx();  // make room for the caller's next attempt
        return false;
    }
    for (uint32_t i = 0; i < len; i++) m_tx.push(src[i]);
    kickTx();
    return true;
}

bool Sio1::writeByte(uint8_t b) {
    bool ok = m_tx.push(b);
    kickTx();
    return ok;
}

}  // namespace psxsplash
