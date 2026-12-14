#pragma once
// An update over the control protocol (docs/control-protocol.md, "Updates"): a new app streamed
// over SysEx into the spare OTA slot, checked as it arrives and before it is booted. Pure: the
// flash and the signature check are the device's (ota/receiver_esp.h).
//
// Refused unless it comes on the configuration port; the image must be for this chip (its header)
// and this device (the tag MC_IMAGE_TAG() puts in every firmware), the size announced, the SHA-256
// announced, and signed by a key this firmware trusts. The running app is never touched; the new
// one boots pending verify (ota/health.h) and must be confirmed by the host.
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "../control_protocol.h"
#include "sha256.h"

namespace mc::ota {

namespace cmd {
static constexpr uint8_t BEGIN = 0x40, DATA = 0x41, DATA_ACK = 0x42, END = 0x43, ABORT = 0x44,
                         CONFIRM = 0x45, STATUS_REQ = 0x46, STATUS = 0x47, BOOTLOADER = 0x48;
}

// NAK reasons past the protocol's own (1..4).
enum Reason : uint8_t {
  R_STATE = 5,     // not now (an update already running, or none to continue)
  R_SIZE = 6,      // bigger than the spare slot, or not the size announced
  R_MODEL = 7,     // for another model of the family
  R_SEQ = 8,       // not the chunk expected (the expected one follows)
  R_FLASH = 9,     // the flash refused
  R_IMAGE = 10,    // not an app image for this chip
  R_HASH = 11,     // its SHA-256 is not the one announced
  R_SIGNATURE = 12,// signed by no key this firmware trusts
  R_PORT = 13,     // only on the configuration port
  R_DEVICE = 14,   // the image is another device's firmware (or carries no tag)
};

static constexpr size_t CHUNK = 98;   // bytes of image a DATA message carries at most (112 on the wire)
static constexpr uint8_t WINDOW = 4;  // DATA messages a host may send before their acks
static constexpr uint32_t IDLE_MS = 10000; // an update with no data this long is abandoned

// 8-to-7 packing: each group of up to 7 bytes as a byte of their top bits (bit i for byte i), then
// their low 7 bits. Returns the bytes written, or 0 when `out` is too small.
inline size_t pack7(const uint8_t* in, size_t n, uint8_t* out, size_t cap) {
  size_t o = 0;
  for (size_t i = 0; i < n; i += 7) {
    const size_t g = (n - i) < 7 ? (n - i) : 7;
    if (o + 1 + g > cap) return 0;
    uint8_t top = 0;
    for (size_t k = 0; k < g; ++k) top |= static_cast<uint8_t>((in[i + k] >> 7) << k);
    out[o++] = top;
    for (size_t k = 0; k < g; ++k) out[o++] = in[i + k] & 0x7F;
  }
  return o;
}

// The reverse; returns the bytes written, or 0 when `out` is too small or a byte has its top bit.
inline size_t unpack7(const uint8_t* in, size_t n, uint8_t* out, size_t cap) {
  size_t o = 0;
  for (size_t i = 0; i < n;) {
    const uint8_t top = in[i++];
    const size_t g = (n - i) < 7 ? (n - i) : 7;
    if (top & 0x80 || g == 0 || o + g > cap) return 0;
    for (size_t k = 0; k < g; ++k, ++i) {
      if (in[i] & 0x80) return 0;
      out[o++] = static_cast<uint8_t>(in[i] | (((top >> k) & 1) << 7));
    }
  }
  return o;
}

inline uint32_t rd21(const uint8_t* p) { return (uint32_t(p[0] & 0x7F) << 14) | (uint32_t(p[1] & 0x7F) << 7) | (p[2] & 0x7F); }
inline uint32_t rd32(const uint8_t* p) {
  return (uint32_t(p[0] & 0x0F) << 28) | (uint32_t(p[1] & 0x7F) << 21) | (uint32_t(p[2] & 0x7F) << 14) |
         (uint32_t(p[3] & 0x7F) << 7) | (p[4] & 0x7F);
}

// The tag every firmware carries, "MCIMG1:<device id>", as MC_OTA_UPDATES() or MC_IMAGE_TAG() (tag.h) writes it. Kept here
// XOR 0x55, so the receiver's own copy of the pattern isn't itself a tag in the image.
class TagScanner {
public:
  static constexpr size_t ID_MAX = 24;
  void reset() { matched = 0; idLen = 0; found = false; overlong = false; reading = false; }
  void feed(const uint8_t* d, size_t n) {
    static constexpr uint8_t P[7] = {'M' ^ 0x55, 'C' ^ 0x55, 'I' ^ 0x55, 'M' ^ 0x55, 'G' ^ 0x55, '1' ^ 0x55, ':' ^ 0x55};
    for (size_t i = 0; i < n && !found; ++i) {
      const uint8_t b = d[i];
      if (reading) {
        if (b == 0) {
          if (idLen > 0 && !overlong) {
            found = true;
          } else {
            reading = false;
            matched = 0;
          }
        } else if (idLen < ID_MAX) {
          id[idLen++] = static_cast<char>(b);
        } else {
          overlong = true;
        }
        continue;
      }
      if ((b ^ 0x55) == P[matched]) {
        if (++matched == sizeof(P)) { reading = true; idLen = 0; overlong = false; }
      } else {
        matched = ((b ^ 0x55) == P[0]) ? 1 : 0;
      }
    }
  }
  bool isFound() const { return found; }
  bool is(const char* device) const {
    return found && strlen(device) == idLen && memcmp(device, id, idLen) == 0;
  }

private:
  size_t matched = 0, idLen = 0;
  char id[ID_MAX];
  bool found = false, overlong = false, reading = false;
};

// The spare slot, as the device writes it.
class Flash {
public:
  virtual ~Flash() = default;
  virtual uint32_t slotSize() = 0;
  virtual bool begin(uint32_t size) = 0;
  virtual bool write(const uint8_t* d, size_t n) = 0;
  // Validate what was written and make it the app the next boot starts.
  virtual bool finish() = 0;
  virtual void abort() = 0;
};

// Whether a signature over an image's SHA-256 is one this firmware trusts (ECDSA P-256, r || s).
class Verifier {
public:
  virtual ~Verifier() = default;
  virtual bool verify(const uint8_t hash[32], const uint8_t sig[64]) = 0;
};

class Receiver : public SysExExtension {
public:
  enum State : uint8_t { IDLE = 0, RECEIVING = 1, DONE = 2 };

  // `chipId` as an ESP image header says it (esp32s3 9, esp32c3 5).
  Receiver(Flash& f, Verifier& v, const char* deviceId, uint8_t model, uint16_t chipId)
      : flash(f), verifier(v), device(deviceId), modelId(model), chip(chipId) {}

  bool owns(uint8_t c) const override { return c >= cmd::BEGIN && c <= cmd::BOOTLOADER; }

  void handle(uint8_t c, const uint8_t* p, size_t plen, MidiOut& out, bool fromConfigPort) override {
    activity = true;
    if (!fromConfigPort) { nak(out, c, R_PORT); return; }
    switch (c) {
      case cmd::BEGIN: begin(p, plen, out); break;
      case cmd::DATA: data(p, plen, out); break;
      case cmd::END: end(p, plen, out); break;
      case cmd::ABORT:
        if (state == RECEIVING) flash.abort();
        if (state != DONE) state = IDLE;
        ack(out, c);
        break;
      case cmd::CONFIRM: confirmed = true; ack(out, c); break;
      case cmd::STATUS_REQ: status(out); break;
      case cmd::BOOTLOADER:
        if (state == RECEIVING) { nak(out, c, R_STATE); break; }
        bootloader = true;
        ack(out, c);
        break;
      default: nak(out, c, proto::NAK_UNKNOWN); break;
    }
  }

  // From loop(): an update gone quiet is abandoned.
  void tick(uint32_t nowMs) {
    if (activity || state != RECEIVING) { lastMs = nowMs; activity = false; return; }
    if (nowMs - lastMs >= IDLE_MS) { flash.abort(); state = IDLE; }
  }

  // What the device does next, each true once.
  bool takeReboot() { bool r = reboot; reboot = false; return r; }
  bool takeBootloader() { bool r = bootloader; bootloader = false; return r; }
  bool takeConfirm() { bool r = confirmed; confirmed = false; return r; }

  // Said in STATUS: whether the running app is pending verify, and its version.
  void setPending(bool p) { pending = p; }
  void setVersion(const char* v) { version = v; }

  State currentState() const { return state; }
  uint32_t receivedBytes() const { return received; }

private:
  void begin(const uint8_t* p, size_t plen, MidiOut& out) {
    // size(u32) model(u7) sha256(32 bytes packed: 37)
    if (state == RECEIVING) { nak(out, cmd::BEGIN, R_STATE); return; }
    if (state == DONE) { nak(out, cmd::BEGIN, R_STATE); return; }
    if (plen < 5 + 1 + 37) { nak(out, cmd::BEGIN, proto::NAK_RANGE); return; }
    const uint32_t sz = rd32(p);
    if (p[5] != modelId) { nak(out, cmd::BEGIN, R_MODEL); return; }
    if (unpack7(p + 6, 37, expected, sizeof(expected)) != 32) { nak(out, cmd::BEGIN, proto::NAK_RANGE); return; }
    if (sz < 256 || sz > flash.slotSize()) { nak(out, cmd::BEGIN, R_SIZE); return; }
    if (!flash.begin(sz)) { nak(out, cmd::BEGIN, R_FLASH); return; }
    size = sz;
    received = 0;
    nextSeq = 0;
    sha.reset();
    tag.reset();
    state = RECEIVING;
    ack(out, cmd::BEGIN);
  }

  void data(const uint8_t* p, size_t plen, MidiOut& out) {
    // seq(u21) packed bytes
    if (state != RECEIVING) { nak(out, cmd::DATA, R_STATE); return; }
    if (plen < 3 + 2) { nak(out, cmd::DATA, proto::NAK_RANGE); return; }
    const uint32_t seq = rd21(p);
    if (seq != nextSeq) { nakSeq(out); return; }
    uint8_t buf[CHUNK];
    const size_t n = unpack7(p + 3, plen - 3, buf, sizeof(buf));
    if (n == 0) { nak(out, cmd::DATA, proto::NAK_RANGE); return; }
    if (received + n > size) { fail(out, cmd::DATA, R_SIZE); return; }
    if (received == 0 && !imageHeaderOk(buf, n)) { fail(out, cmd::DATA, R_IMAGE); return; }
    if (!flash.write(buf, n)) { fail(out, cmd::DATA, R_FLASH); return; }
    sha.update(buf, n);
    tag.feed(buf, n);
    received += n;
    ++nextSeq;
    w.begin(cmd::DATA_ACK);
    w.u21(nextSeq);
    w.end();
    send(out);
  }

  void end(const uint8_t* p, size_t plen, MidiOut& out) {
    // signature (64 bytes packed: 74)
    if (state != RECEIVING) { nak(out, cmd::END, R_STATE); return; }
    uint8_t sig[64];
    if (plen < 74 || unpack7(p, 74, sig, sizeof(sig)) != 64) { nak(out, cmd::END, proto::NAK_RANGE); return; }
    if (received != size) { fail(out, cmd::END, R_SIZE); return; }
    uint8_t got[32];
    sha.finish(got);
    if (memcmp(got, expected, 32) != 0) { fail(out, cmd::END, R_HASH); return; }
    if (!tag.is(device)) { fail(out, cmd::END, R_DEVICE); return; }
    if (!verifier.verify(got, sig)) { fail(out, cmd::END, R_SIGNATURE); return; }
    if (!flash.finish()) { state = IDLE; nak(out, cmd::END, R_FLASH); return; }
    state = DONE;
    reboot = true;
    ack(out, cmd::END);
  }

  void status(MidiOut& out) {
    w.begin(cmd::STATUS);
    w.u7(state);
    w.u7(pending ? 1 : 0);
    w.u7(modelId);
    w.u32(received);
    w.u32(size);
    w.u32(flash.slotSize());
    w.u21(nextSeq);
    w.str(device);
    w.str(version);
    w.end();
    send(out);
  }

  bool imageHeaderOk(const uint8_t* b, size_t n) const {
    return n >= 16 && b[0] == 0xE9 && (uint16_t(b[12]) | (uint16_t(b[13]) << 8)) == chip;
  }

  void fail(MidiOut& out, uint8_t c, uint8_t reason) {
    flash.abort();
    state = IDLE;
    nak(out, c, reason);
  }

  void nakSeq(MidiOut& out) {
    w.begin(proto::NAK);
    w.u7(cmd::DATA);
    w.u7(R_SEQ);
    w.u21(nextSeq);
    w.end();
    send(out);
  }

  void send(MidiOut& out) { out.sysex(w.data(), w.size()); }
  void ack(MidiOut& out, uint8_t c) { w.begin(proto::ACK); w.u7(c); w.end(); send(out); }
  void nak(MidiOut& out, uint8_t c, uint8_t reason) { w.begin(proto::NAK); w.u7(c); w.u7(reason); w.end(); send(out); }

  Flash& flash;
  Verifier& verifier;
  const char* device;
  const char* version = "";
  uint8_t modelId;
  uint16_t chip;
  SysExWriter w;
  Sha256 sha;
  TagScanner tag;
  uint8_t expected[32] = {};
  State state = IDLE;
  uint32_t size = 0, received = 0, nextSeq = 0, lastMs = 0;
  bool activity = false, reboot = false, bootloader = false, confirmed = false, pending = false;
};

} // namespace mc::ota
