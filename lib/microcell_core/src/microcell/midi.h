#pragma once
#include <cstddef>
#include <cstdint>

namespace mc {

// Unified 4-byte MIDI channel/realtime message used across USB Host, UART, and processors.
struct MidiMsg {
  uint8_t port   = 0; // Logical port/cable index (e.g. 0 = MIDI, 1 = DAW)
  uint8_t status = 0; // MIDI status byte (0x80..0xFF)
  uint8_t data1  = 0;
  uint8_t data2  = 0;

  uint8_t type() const { return status & 0xF0; }
  uint8_t channel() const { return static_cast<uint8_t>((status & 0x0F) + 1); } // 1..16
  bool isRealtime() const { return status >= 0xF8; }
  bool isNoteOn() const { return type() == 0x90 && data2 > 0; }
  bool isNoteOff() const { return type() == 0x80 || (type() == 0x90 && data2 == 0); }
  bool isCc() const { return type() == 0xB0; }
  bool isProgramChange() const { return type() == 0xC0; }
  bool isChannelPressure() const { return type() == 0xD0; }
  bool isPitchBend() const { return type() == 0xE0; }

  uint8_t byteLength() const {
    if (status >= 0xF8) return 1;
    uint8_t t = type();
    if (t == 0xC0 || t == 0xD0) return 2;
    if (t >= 0x80 && t <= 0xE0) return 3;
    return 0;
  }

  static uint8_t chNib(uint8_t ch) { return static_cast<uint8_t>((ch - 1) & 0x0F); }

  static MidiMsg noteOn(uint8_t ch, uint8_t note, uint8_t vel, uint8_t port = 0) {
    return {port, static_cast<uint8_t>(0x90 | chNib(ch)), static_cast<uint8_t>(note & 0x7F),
            static_cast<uint8_t>(vel & 0x7F)};
  }
  static MidiMsg noteOff(uint8_t ch, uint8_t note, uint8_t vel = 0, uint8_t port = 0) {
    return {port, static_cast<uint8_t>(0x80 | chNib(ch)), static_cast<uint8_t>(note & 0x7F),
            static_cast<uint8_t>(vel & 0x7F)};
  }
  static MidiMsg cc(uint8_t ch, uint8_t ctrl, uint8_t val, uint8_t port = 0) {
    return {port, static_cast<uint8_t>(0xB0 | chNib(ch)), static_cast<uint8_t>(ctrl & 0x7F),
            static_cast<uint8_t>(val & 0x7F)};
  }
  static MidiMsg programChange(uint8_t ch, uint8_t prog, uint8_t port = 0) {
    return {port, static_cast<uint8_t>(0xC0 | chNib(ch)), static_cast<uint8_t>(prog & 0x7F), 0};
  }
  static MidiMsg channelPressure(uint8_t ch, uint8_t pressure, uint8_t port = 0) {
    return {port, static_cast<uint8_t>(0xD0 | chNib(ch)), static_cast<uint8_t>(pressure & 0x7F), 0};
  }
  static MidiMsg pitchBend(uint8_t ch, uint8_t lsb, uint8_t msb, uint8_t port = 0) {
    return {port, static_cast<uint8_t>(0xE0 | chNib(ch)), static_cast<uint8_t>(lsb & 0x7F),
            static_cast<uint8_t>(msb & 0x7F)};
  }
  static MidiMsg realtime(uint8_t rtByte, uint8_t port = 0) {
    return {port, rtByte, 0, 0};
  }
};

// Lightweight, non-allocating MIDI output sink abstraction (UART, USB, CV/Gate, LED, etc.)
class MidiOut {
public:
  virtual ~MidiOut() = default;

  virtual void writeRaw(const uint8_t* data, size_t len, bool markActivity = true) = 0;
  virtual bool isActive(uint32_t nowMs, uint32_t winMs = 120) const {
    (void)nowMs;
    (void)winMs;
    return false;
  }

  void send(const MidiMsg& msg, bool markActivity = true) {
    uint8_t n = msg.byteLength();
    if (n == 0) return;
    const uint8_t buf[3] = {msg.status, msg.data1, msg.data2};
    writeRaw(buf, n, markActivity);
  }

  void noteOn(uint8_t ch, uint8_t note, uint8_t vel) {
    send(MidiMsg::noteOn(ch, note, vel));
  }
  void noteOff(uint8_t ch, uint8_t note, uint8_t vel = 0) {
    send(MidiMsg::noteOff(ch, note, vel));
  }
  void cc(uint8_t ch, uint8_t ctrl, uint8_t val) {
    send(MidiMsg::cc(ch, ctrl, val));
  }
  void programChange(uint8_t ch, uint8_t prog) {
    send(MidiMsg::programChange(ch, prog));
  }
  void bankProgram(uint8_t ch, uint8_t bankMsb, uint8_t prog) {
    cc(ch, 0, bankMsb);
    programChange(ch, prog);
  }
  void channelPressure(uint8_t ch, uint8_t pressure) {
    send(MidiMsg::channelPressure(ch, pressure));
  }
  void pitchBend(uint8_t ch, uint8_t lsb, uint8_t msb) {
    send(MidiMsg::pitchBend(ch, lsb, msb));
  }
  void nrpn(uint8_t ch, uint8_t msb, uint8_t lsb, uint8_t val) {
    uint8_t st = static_cast<uint8_t>(0xB0 | MidiMsg::chNib(ch));
    const uint8_t msg[9] = {
      st, 0x63, static_cast<uint8_t>(msb & 0x7F),
      st, 0x62, static_cast<uint8_t>(lsb & 0x7F),
      st, 0x06, static_cast<uint8_t>(val & 0x7F)
    };
    writeRaw(msg, sizeof(msg));
  }
  void sysex(const uint8_t* data, size_t len) {
    writeRaw(data, len);
  }
  void realtime(uint8_t rtByte, bool markActivity = false) {
    writeRaw(&rtByte, 1, markActivity);
  }
  void panic() {
    for (uint8_t ch = 1; ch <= 16; ++ch) {
      uint8_t st = static_cast<uint8_t>(0xB0 | MidiMsg::chNib(ch));
      const uint8_t msg[9] = {st, 64, 0, st, 123, 0, st, 120, 0};
      writeRaw(msg, sizeof(msg));
    }
  }
};

// Assembles SysEx from a byte stream or USB-MIDI packets into a fixed buffer; longer ones are
// dropped whole.
class SysExAssembler {
public:
  static constexpr size_t CAP = 128;

  // Feed one byte; true when a complete F0..F7 message is ready in data()/size().
  bool feed(uint8_t b) {
    if (b >= 0xF8) return false; // realtime interleaves
    if (b == 0xF0) { n = 0; active = true; dropped = false; buf[n++] = b; return false; }
    if (!active) return false;
    if (b == 0xF7) {
      active = false;
      if (dropped || n + 1 > CAP) return false;
      buf[n++] = b;
      return true;
    }
    if (b & 0x80) { active = false; return false; } // any other status ends it, unfinished
    if (n < CAP) buf[n++] = b; else dropped = true;
    return false;
  }

  const uint8_t* data() const { return buf; }
  size_t size() const { return n; }

private:
  uint8_t buf[CAP];
  size_t n = 0;
  bool active = false;
  bool dropped = false;
};

// Symmetric, non-allocating MIDI input source abstraction (UART RX, USB Host, USB Device, etc.)
class MidiIn {
public:
  virtual ~MidiIn() = default;

  // Pop next complete MIDI message if available; returns false when queue/buffer is empty.
  virtual bool poll(MidiMsg& out) = 0;

  virtual bool isActive(uint32_t nowMs, uint32_t winMs = 120) const {
    (void)nowMs;
    (void)winMs;
    return false;
  }

  // Complete SysEx messages are handed to this callback from inside poll() (and so from drain()),
  // on the caller's core; transports that don't assemble SysEx never call it.
  using SysExFn = void (*)(void* ctx, const uint8_t* data, size_t len, uint8_t port);
  void onSysEx(SysExFn fn, void* ctx = nullptr) {
    sysexFn = fn;
    sysexCtx = ctx;
  }

  template <typename Fn>
  size_t drain(Fn&& fn) {
    size_t count = 0;
    MidiMsg msg;
    while (poll(msg)) {
      fn(msg);
      ++count;
    }
    return count;
  }

protected:
  void emitSysEx(const uint8_t* data, size_t len, uint8_t port) {
    if (sysexFn) sysexFn(sysexCtx, data, len, port);
  }

private:
  SysExFn sysexFn = nullptr;
  void* sysexCtx = nullptr;
};

// Pure, zero-heap MIDI 1.0 byte-stream parser (reusable across UART, BLE, UDP, and native tests).
// Supports Running Status, interleaved System Realtime (0xF8..0xFF) without disturbing
// running status or in-progress data bytes, System Common skipping, and safe SysEx skipping.
class MidiStreamParser {
public:
  void reset() {
    runningStatus = 0;
    expectedBytes = 2;
    dataIdx = 0;
    skipCommonBytes = 0;
    inSysEx = false;
  }

  // Feed one raw byte; returns true and populates `out` when a complete message is ready.
  bool feed(uint8_t b, MidiMsg& out, uint8_t portId = 0) {
    // 1. System Real-Time (0xF8..0xFF): may interleave anywhere without disturbing running status
    if (b >= 0xF8) {
      out = MidiMsg::realtime(b, portId);
      return true;
    }

    // 2. System Common & SysEx boundaries (0xF0..0xF7)
    if (b >= 0xF0) {
      runningStatus = 0;
      dataIdx = 0;
      if (b == 0xF0) {
        inSysEx = true;
        skipCommonBytes = 0;
      } else if (b == 0xF7) {
        inSysEx = false;
        skipCommonBytes = 0;
      } else {
        inSysEx = false;
        // 0xF1 (MTC) & 0xF3 (Song Select) take 1 data byte; 0xF2 (SPP) takes 2; 0xF6 (Tune) takes 0
        skipCommonBytes = (b == 0xF2) ? 2 : ((b == 0xF1 || b == 0xF3) ? 1 : 0);
      }
      return false;
    }

    // 3. Channel Voice Status (0x80..0xEF)
    if (b & 0x80) {
      inSysEx = false;
      skipCommonBytes = 0;
      runningStatus = b;
      dataIdx = 0;
      uint8_t cmd = b & 0xF0;
      expectedBytes = (cmd == 0xC0 || cmd == 0xD0) ? 1 : 2;
      return false;
    }

    // 4. Data byte (0x00..0x7F)
    if (inSysEx) return false;
    if (skipCommonBytes > 0) {
      --skipCommonBytes;
      return false;
    }
    if (runningStatus == 0) return false;

    dataBuf[dataIdx++] = b;
    if (dataIdx >= expectedBytes) {
      out.port   = portId;
      out.status = runningStatus;
      out.data1  = dataBuf[0];
      out.data2  = (expectedBytes > 1) ? dataBuf[1] : 0;
      dataIdx = 0;
      return true;
    }
    return false;
  }

  bool isInSysEx() const { return inSysEx; }
  uint8_t currentRunningStatus() const { return runningStatus; }

private:
  uint8_t runningStatus = 0;
  uint8_t expectedBytes = 2;
  uint8_t dataBuf[2] = {0, 0};
  uint8_t dataIdx = 0;
  uint8_t skipCommonBytes = 0;
  bool inSysEx = false;
};

} // namespace mc
