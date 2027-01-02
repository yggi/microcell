#pragma once
// A device's library of cells pieces over the control protocol (docs/control-protocol.md, "Cells"): numbered slots, each
// a piece's bytecode and its name, written by a host over SysEx, kept by the device and played without the host. The
// slots are the engine's programs, those past the instruments a firmware carries. Pure: where a piece is kept and what
// plays it are the device's (Shelf, Player; shelf_fs.h keeps them as files).
//
// A piece is whole before anything is written: its size, its hash and that this firmware plays it are checked first, so
// a failed transfer leaves the slot as it was. All of it only on the configuration port.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "../control_protocol.h"
#include "../files/worker.h"
#include "../ota/receiver.h"

namespace mc::cells::library {

namespace cmd {
static constexpr uint8_t ABOUT_REQ = 0x70, ABOUT = 0x71, LIST_REQ = 0x72, LIST = 0x73, BEGIN = 0x74, DATA = 0x75, DATA_ACK = 0x76,
                         END = 0x77, ABORT = 0x78, READ_REQ = 0x79, READ = 0x7A, ERASE = 0x7B, PLAYING_REQ = 0x7C, PLAYING = 0x7D;
}

// NAK reasons, numbered as the updates' (ota/receiver.h); past those, one of its own
enum Reason : uint8_t {
  R_STATE = ota::R_STATE, R_SIZE = ota::R_SIZE, R_SEQ = ota::R_SEQ, R_KEPT = ota::R_FLASH, R_HASH = ota::R_HASH, R_PORT = ota::R_PORT,
  R_UNPLAYABLE = 15,  // this firmware can't play it: why follows, as text
};

static constexpr size_t CHUNK = ota::CHUNK;        // bytes of a piece a DATA or READ message carries at most
static constexpr size_t LARGEST = 16 * 1024;       // a piece's bytecode (the largest of cells' examples: 3.3 KB)
static constexpr size_t LONGEST_NAME = 40, LONGEST_WHY = 100, LONGEST_KNOB = 12;
static constexpr uint32_t IDLE_MS = 10000;         // a transfer with no message this long is abandoned

inline uint32_t hashOf(const uint8_t* d, size_t n) {  // FNV-1a, as the manifest's
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < n; ++i) h = (h ^ d[i]) * 16777619u;
  return h;
}

struct Entry {
  uint16_t slot = 0;
  uint32_t size = 0, hash = 0;
  std::string name;
};

// Where the pieces are kept: slots first() to last(), as programs
class Shelf {
public:
  virtual ~Shelf() = default;
  virtual uint16_t first() const = 0;
  virtual uint16_t last() const = 0;
  virtual const Entry* find(uint16_t slot) const = 0;           // null where it is empty
  virtual const Entry* from(uint16_t slot) const = 0;           // the first at `slot` or after it
  virtual bool read(uint16_t slot, std::vector<uint8_t>& code) = 0;  // false where it isn't the piece that was written
  // Kept whole or not at all: what the slot held stays where it fails
  virtual bool write(uint16_t slot, const std::string& name, const std::vector<uint8_t>& code) = 0;
  // The same in two halves, for a library with a worker: what takes the disk's time, which touches nothing find() reads,
  // then the rest where the library runs. A shelf without halves does it all in the second.
  virtual bool put(uint16_t slot, const std::string& name, const std::vector<uint8_t>& code) { return (void)slot, (void)name, (void)code, true; }
  virtual bool note(uint16_t slot, const std::string& name, const std::vector<uint8_t>& code) { return write(slot, name, code); }
  virtual bool erase(uint16_t slot) = 0;
  virtual uint32_t freeBytes() = 0;
  // Which slots a host may write, and which can only be read: those of a second kind are numbered past last()
  virtual bool takes(uint16_t slot) const { return slot >= first() && slot <= last(); }
  virtual bool fixed(uint16_t slot) const { return slot < first(); }
};

// What plays them, and what it plays now
struct Playing {
  static constexpr uint16_t BY_CC = 0x3FFF;  // a knob that is no control: turned by its CC on the channel asked about
  enum State : uint8_t { None = 0, Building = 1, Ready = 2, Refused = 3 };
  struct Knob {
    std::string name;
    uint16_t nrpn = 0, value = 0;  // as the protocol sets it
  };
  State state = None;
  uint16_t program = 0;
  bool kit = false;
  std::string name, why;
  std::vector<Knob> knobs;
  std::vector<uint8_t> drums{};  // a kit's: the note each is played by, in its order
  // A device with a clock says where that is: 24 ticks a beat since its start, at `running`
  bool clocked = false, running = false;
  uint32_t ticks = 0;
};
class Player {
public:
  virtual ~Player() = default;
  virtual uint8_t profile() const = 0;  // the highest it reads (cells decision 139)
  virtual uint8_t voices() const = 0;
  virtual bool plays(uint16_t slot, const std::vector<uint8_t>& code, std::string& why) = 0;
  virtual void playing(Playing& out, int channel) = 0;  // what `channel` (1 to 16) plays
  virtual bool busy() { return false; }         // nothing written now (a flash write stops the sound)
  virtual void changed(uint16_t slot) { (void)slot; }  // written or erased
};

class Library : public SysExExtension {
public:
  Library(Shelf& s, Player& p, uint8_t bytecodeVersion) : shelf(s), player(p), version(bytecodeVersion) {}

  // A piece kept by a worker, away from the loop that handles the messages, and its end answered from tick(): the
  // configuration port's MidiOut then stays for good. Without one it is kept before end() returns.
  void setWorker(files::Worker* w) { worker = w; }

  bool owns(uint8_t c) const override { return c >= cmd::ABOUT_REQ && c <= cmd::PLAYING; }

  void handle(uint8_t c, const uint8_t* p, size_t n, MidiOut& out, bool fromConfigPort) override {
    active = true;
    if (!fromConfigPort) return nak(out, c, R_PORT);
    switch (c) {
      case cmd::ABOUT_REQ: return about(out);
      case cmd::LIST_REQ: return n < 2 ? nak(out, c, proto::NAK_RANGE) : list(rd14(p), out);
      case cmd::BEGIN: return begin(p, n, out);
      case cmd::DATA: return data(p, n, out);
      case cmd::END: return end(out);
      case cmd::ABORT: return drop(), ack(out, c);
      case cmd::READ_REQ: return n < 4 ? nak(out, c, proto::NAK_RANGE) : read(rd14(p), rd14(p + 2), out);
      case cmd::ERASE: return n < 2 ? nak(out, c, proto::NAK_RANGE) : erase(rd14(p), out);
      case cmd::PLAYING_REQ: return n && (p[0] < 1 || p[0] > 16) ? nak(out, c, proto::NAK_RANGE) : playing(n ? p[0] : 1, out);
      default: return nak(out, c, proto::NAK_UNKNOWN);
    }
  }

  // From loop(): a transfer gone quiet is abandoned
  void tick(uint32_t nowMs) {
    job.poll();
    if (active || !receiving) return void((lastMs = nowMs, active = false));
    if (nowMs - lastMs >= IDLE_MS) drop();
  }

private:
  void drop() {
    receiving = false;
    std::vector<uint8_t>().swap(code);
  }

  void about(MidiOut& out) {
    w.begin(cmd::ABOUT);
    w.u7(receiving ? 1 : 0);
    w.u7(version);
    w.u32(0);  // (a dictionary's hash, before bytecode version 3: kept, so that what follows stays where a host reads it)
    w.u7(player.profile());
    w.u7(player.voices());
    w.u14(shelf.first());
    w.u14(shelf.last());
    w.u21(LARGEST);
    w.u32(shelf.freeBytes());
    w.u21(nextSeq);
    send(out);
  }

  // The slots in use from `slot` on, as many as a message holds; a host asks for the rest from the last one's next
  void list(uint16_t slot, MidiOut& out) {
    uint8_t count = 0;
    size_t bytes = 0;
    const Entry* first = shelf.from(slot);
    const Entry* e = first;
    for (; e && count < 0x7F; e = shelf.from(static_cast<uint16_t>(e->slot + 1))) {
      const size_t more = 2 + 3 + 5 + e->name.size() + 1;
      if (bytes + more > SysExWriter::CAP - 8) break;
      bytes += more, ++count;
    }
    w.begin(cmd::LIST);
    w.u7(e ? 0 : 1);
    w.u7(count);
    for (e = first; count > 0; --count, e = shelf.from(static_cast<uint16_t>(e->slot + 1))) {
      w.u14(e->slot);
      w.u21(e->size);
      w.u32(e->hash);
      w.str(e->name.c_str());
    }
    send(out);
  }

  void begin(const uint8_t* p, size_t n, MidiOut& out) {
    // slot(u14) size(u21) hash(u32) name 00
    if (n < 2 + 3 + 5 + 2) return nak(out, cmd::BEGIN, proto::NAK_RANGE);
    // (the slot being received begun again: its sender lost its way, and starts over)
    if ((receiving && rd14(p) != slotTo) || player.busy() || !job.idle()) return nak(out, cmd::BEGIN, R_STATE);
    drop();
    slotTo = rd14(p);
    if (!shelf.takes(slotTo)) return nak(out, cmd::BEGIN, shelf.fixed(slotTo) ? proto::NAK_READONLY : proto::NAK_RANGE);
    size = ota::rd21(p + 2);
    if (size == 0 || size > LARGEST) return nak(out, cmd::BEGIN, R_SIZE);
    hash = ota::rd32(p + 5);
    name.clear();
    for (size_t i = 10; i < n && p[i] && name.size() < LONGEST_NAME; ++i)
      if (p[i] >= 0x20 && p[i] < 0x7F) name += static_cast<char>(p[i]);
    if (name.empty()) return nak(out, cmd::BEGIN, proto::NAK_RANGE);
    code.clear();
    code.reserve(size);
    nextSeq = 0;
    receiving = true;
    ack(out, cmd::BEGIN);
  }

  void data(const uint8_t* p, size_t n, MidiOut& out) {
    // seq(u21) bytes packed
    if (!receiving) return nak(out, cmd::DATA, R_STATE);
    if (n < 3 + 2) return nak(out, cmd::DATA, proto::NAK_RANGE);
    if (ota::rd21(p) != nextSeq) {
      w.begin(proto::NAK);
      w.u7(cmd::DATA);
      w.u7(R_SEQ);
      w.u21(nextSeq);
      return send(out);
    }
    uint8_t buf[CHUNK];
    const size_t got = ota::unpack7(p + 3, n - 3, buf, sizeof(buf));
    if (got == 0) return nak(out, cmd::DATA, proto::NAK_RANGE);
    if (code.size() + got > size) return drop(), nak(out, cmd::DATA, R_SIZE);
    code.insert(code.end(), buf, buf + got);
    ++nextSeq;
    w.begin(cmd::DATA_ACK);
    w.u21(nextSeq);
    send(out);
  }

  void end(MidiOut& out) {
    if (!receiving) return nak(out, cmd::END, R_STATE);
    std::string why;
    uint8_t reason = 0;
    if (code.size() != size) reason = R_SIZE;
    else if (hashOf(code.data(), code.size()) != hash) reason = R_HASH;
    else if (player.busy()) reason = R_STATE;
    else if (!player.plays(slotTo, code, why)) reason = R_UNPLAYABLE;
    else if (worker) return keep(out);
    else if (!shelf.write(slotTo, name, code)) reason = R_KEPT;
    drop();
    if (reason) return nak(out, cmd::END, reason, why);
    player.changed(slotTo);
    ack(out, cmd::END);
  }
  void keep(MidiOut& out) {
    struct Piece {
      uint16_t slot;
      std::string name;
      std::vector<uint8_t> code;
      bool kept = false;
    };
    auto p = std::make_shared<Piece>(Piece{slotTo, name, std::move(code)});
    drop();
    MidiOut* to = &out;
    job.set([this, p] { p->kept = shelf.put(p->slot, p->name, p->code); },
            [this, p, to] {
              if (!p->kept || !shelf.note(p->slot, p->name, p->code)) return nak(*to, cmd::END, R_KEPT);
              player.changed(p->slot);
              ack(*to, cmd::END);
            });
    worker->give(job);
  }

  void read(uint16_t slot, uint16_t chunk, MidiOut& out) {
    const Entry* e = shelf.find(slot);
    const size_t chunks = e ? (e->size + CHUNK - 1) / CHUNK : 0;
    if (chunk >= chunks) return nak(out, cmd::READ_REQ, proto::NAK_RANGE);
    std::vector<uint8_t> all;
    if (!shelf.read(slot, all)) return nak(out, cmd::READ_REQ, R_KEPT);
    const size_t at = chunk * CHUNK, n = all.size() - at < CHUNK ? all.size() - at : CHUNK;
    uint8_t packed[CHUNK + CHUNK / 7 + 1];
    const size_t m = ota::pack7(all.data() + at, n, packed, sizeof(packed));
    w.begin(cmd::READ);
    w.u14(slot);
    w.u14(chunk);
    w.u14(static_cast<uint16_t>(chunks));
    for (size_t i = 0; i < m; ++i) w.put(packed[i]);
    send(out);
  }

  void erase(uint16_t slot, MidiOut& out) {
    if (!shelf.takes(slot)) return nak(out, cmd::ERASE, shelf.fixed(slot) ? proto::NAK_READONLY : proto::NAK_RANGE);
    if (receiving || player.busy() || !job.idle()) return nak(out, cmd::ERASE, R_STATE);
    if (shelf.find(slot)) {
      if (!shelf.erase(slot)) return nak(out, cmd::ERASE, R_KEPT);
      player.changed(slot);
    }
    ack(out, cmd::ERASE);
  }

  void playing(int channel, MidiOut& out) {
    Playing now;
    player.playing(now, channel);
    w.begin(cmd::PLAYING);
    w.u7(now.state);
    w.u14(now.program);
    w.u7(now.kit ? 1 : 0);
    w.str(now.name.substr(0, LONGEST_NAME).c_str());
    w.str(now.why.substr(0, LONGEST_WHY).c_str());
    const size_t knobs = now.why.empty() ? (now.knobs.size() < 8 ? now.knobs.size() : 8) : 0;
    w.u7(static_cast<uint8_t>(knobs));
    for (size_t k = 0; k < knobs; ++k) {
      w.u14(now.knobs[k].nrpn);
      w.u14(now.knobs[k].value);
      w.str(now.knobs[k].name.substr(0, LONGEST_KNOB).c_str());
    }
    const size_t drums = now.why.empty() ? (now.drums.size() < 16 ? now.drums.size() : 16) : 0;
    w.u7(static_cast<uint8_t>(drums));
    for (size_t k = 0; k < drums; ++k) w.u7(now.drums[k]);
    if (now.clocked) w.u7(now.running ? 1 : 0), w.u21(now.ticks & 0x1FFFFF);
    send(out);
  }

  void send(MidiOut& out) {
    w.end();
    out.sysex(w.data(), w.size());
  }
  void ack(MidiOut& out, uint8_t c) {
    w.begin(proto::ACK);
    w.u7(c);
    send(out);
  }
  void nak(MidiOut& out, uint8_t c, uint8_t reason, const std::string& why = "") {
    w.begin(proto::NAK);
    w.u7(c);
    w.u7(reason);
    if (!why.empty()) w.str(why.substr(0, LONGEST_WHY).c_str());
    send(out);
  }

  files::Worker* worker = nullptr;
  files::Job job;
  Shelf& shelf;
  Player& player;
  uint8_t version;
  SysExWriter w;
  bool receiving = false, active = false;
  uint16_t slotTo = 0;
  uint32_t size = 0, hash = 0, nextSeq = 0, lastMs = 0;
  std::string name;
  std::vector<uint8_t> code;
};

// ---- a slot as a file: "MCS1", the name (its length, its bytes), the bytecode's hash (four bytes, the lowest first),
// the bytecode. So a piece carries its name, and one half written is known.

inline std::vector<uint8_t> toFile(const std::string& name, const std::vector<uint8_t>& code) {
  const uint32_t h = hashOf(code.data(), code.size());
  std::vector<uint8_t> f = {'M', 'C', 'S', '1', static_cast<uint8_t>(name.size())};
  f.reserve(9 + name.size() + code.size());
  f.insert(f.end(), name.begin(), name.end());
  for (int k = 0; k < 4; ++k) f.push_back(static_cast<uint8_t>(h >> 8 * k));
  f.insert(f.end(), code.begin(), code.end());
  return f;
}
// False where it is no such file, or not whole; `code` may be left out
inline bool fromFile(const std::vector<uint8_t>& f, Entry& e, std::vector<uint8_t>* code = nullptr) {
  if (f.size() < 5 || std::memcmp(f.data(), "MCS1", 4) != 0) return false;
  const size_t at = 5 + static_cast<size_t>(f[4]) + 4;
  if (f[4] > LONGEST_NAME || f.size() <= at) return false;
  e.name.assign(reinterpret_cast<const char*>(f.data()) + 5, f[4]);
  e.size = static_cast<uint32_t>(f.size() - at);
  e.hash = 0;
  for (int k = 0; k < 4; ++k) e.hash |= static_cast<uint32_t>(f[at - 4 + static_cast<size_t>(k)]) << 8 * k;
  if (hashOf(f.data() + at, e.size) != e.hash) return false;
  if (code) code->assign(f.begin() + static_cast<long>(at), f.end());
  return true;
}

}  // namespace mc::cells::library
