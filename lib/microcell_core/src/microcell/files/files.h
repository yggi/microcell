#pragma once
// A device's files over the control protocol (docs/control-protocol.md, "Files"): the folders a device names, listed,
// read, written and erased by path, whatever they hold. So a host keeps a copy of what is on a card and puts it back
// without knowing each kind of file, and a new kind needs no command of its own. Pure: where they are is the device's
// (Disk; disk_fs.h), and so is what may be in them (Keeper).
//
// A file arrives whole before anything is written: its size, its hash and that the device can read it are checked first,
// then it is written beside the old one and put in its place. One read is read whole at its opening, so its parts are of
// one moment. What takes the disk's time is done by a worker (worker.h), and answered from tick().
// Only on the configuration port, whose MidiOut stays for good: an answer may come later than its request.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "../control_protocol.h"
#include "../ota/receiver.h"
#include "worker.h"

namespace mc::files {

namespace cmd {
static constexpr uint8_t ABOUT_REQ = 0x52, ABOUT = 0x53, LIST_REQ = 0x54, LIST = 0x55, OPEN = 0x56, OPENED = 0x57, PART_REQ = 0x58, PART = 0x59,
                         BEGIN = 0x5A, DATA = 0x5B, DATA_ACK = 0x5C, END = 0x5D, ABORT = 0x5E, ERASE = 0x5F;
}

// NAK reasons, numbered as the library of cells' (cells/library.h); past those, one of its own
enum Reason : uint8_t {
  R_STATE = ota::R_STATE, R_SIZE = ota::R_SIZE, R_SEQ = ota::R_SEQ, R_KEPT = ota::R_FLASH, R_HASH = ota::R_HASH, R_PORT = ota::R_PORT,
  R_UNREADABLE = 15,  // the device can't use such a file: why follows, as text
  R_NONE = 16,        // there is no such file or folder
};

static constexpr size_t CHUNK = ota::CHUNK;     // bytes of a file a DATA or PART message carries at most
static constexpr size_t LARGEST = 256 * 1024;   // a file's bytes
static constexpr size_t LONGEST_PATH = 96, LONGEST_WHY = 100;
static constexpr uint32_t IDLE_MS = 10000;      // a transfer with no message this long is abandoned

using Bytes = std::vector<uint8_t>;

inline uint32_t hashOf(const uint8_t* d, size_t n) {  // FNV-1a, as the manifest's
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < n; ++i) h = (h ^ d[i]) * 16777619u;
  return h;
}

// A name a file may have on FAT and in a message: printable ASCII, none of the signs FAT refuses, no '.' first (those are
// the device's own: what it is saving) and no '.' or space last
inline bool nameFits(const std::string& n) {
  if (n.empty() || n[0] == '.' || n[0] == ' ' || n.back() == '.' || n.back() == ' ') return false;
  for (const char c : n)
    if (c < 0x20 || c > 0x7E || std::strchr("\\/:*?\"<>|", c)) return false;
  return true;
}

struct Entry {
  bool folder = false;
  uint32_t size = 0;
  std::string name;
};

// Where the files are. Called on the worker alone.
class Disk {
public:
  virtual ~Disk() = default;
  virtual bool there() = 0;                                              // (a card may be out)
  virtual bool list(const std::string& folder, std::vector<Entry>& out) = 0;  // false: no such folder
  virtual bool size(const std::string& path, uint32_t& bytes) = 0;       // false: no such file
  virtual bool read(const std::string& path, Bytes& out) = 0;
  // Kept whole or not at all, its folders made; what the path held stays where it fails
  virtual bool write(const std::string& path, const Bytes& data) = 0;
  virtual bool erase(const std::string& path) = 0;                       // a file, or a folder with nothing in it
  virtual uint32_t freeBytes() = 0;
};

// What the device makes of its files
class Keeper {
public:
  virtual ~Keeper() = default;
  // Whether it can use such a file at such a path; false and why. On the worker: it may touch nothing of the device's.
  virtual bool reads(const std::string& path, const Bytes& data, std::string& why) { return (void)path, (void)data, (void)why, true; }
  virtual void changed(const std::string& path, const Bytes& data) { (void)path, (void)data; }  // written; on the caller's task
  virtual void erased(const std::string& path) { (void)path; }
};

class Files : public SysExExtension {
public:
  Files(Disk& d, Keeper& k, Worker& w, const char* const* folders, uint8_t count, uint32_t largest = LARGEST)
      : disk(d), keeper(k), worker(w), folders(folders), folderCount(count), largest(largest) {}

  bool owns(uint8_t c) const override { return c >= cmd::ABOUT_REQ && c <= cmd::ERASE; }

  // Whether a path is one a host may name: in one of the folders, each name on it one that fits; `folder`: one of them itself too
  bool pathFits(const std::string& path, bool folder = false) const {
    if (path.size() > LONGEST_PATH) return false;
    for (uint8_t i = 0; i < folderCount; ++i) {
      const std::string top = folders[i];
      if (path == top) return folder;
      if (path.compare(0, top.size(), top) != 0 || path[top.size()] != '/') continue;
      for (size_t at = top.size(); at != std::string::npos;) {
        const size_t next = path.find('/', at + 1);
        if (!nameFits(path.substr(at + 1, next == std::string::npos ? next : next - at - 1))) return false;
        at = next;
      }
      return true;
    }
    return false;
  }

  void handle(uint8_t c, const uint8_t* p, size_t n, MidiOut& out, bool fromConfigPort) override {
    active = true;
    if (!fromConfigPort) return nak(out, c, R_PORT);
    switch (c) {
      case cmd::ABOUT_REQ: return about(out);
      case cmd::LIST_REQ: return n < 3 ? nak(out, c, proto::NAK_RANGE) : list(rd14(p), text(p + 2, n - 2), out);
      case cmd::OPEN: return open(text(p, n), out);
      case cmd::PART_REQ: return n < 3 ? nak(out, c, proto::NAK_RANGE) : part(ota::rd21(p), out);
      case cmd::BEGIN: return begin(p, n, out);
      case cmd::DATA: return data(p, n, out);
      case cmd::END: return end(out);
      case cmd::ABORT: return drop(), ack(out, c);
      case cmd::ERASE: return erase(text(p, n), out);
      default: return nak(out, c, proto::NAK_UNKNOWN);
    }
  }

  // From the loop that handles the messages: what the worker finished answered, and what has gone quiet let go
  void tick(uint32_t nowMs) {
    job.poll();
    if (active || !job.idle()) return void((lastMs = nowMs, active = false));
    if (nowMs - lastMs < IDLE_MS) return;
    drop();
    close();
    listed.clear(), listedAt.clear();
  }

  // Once, as the device starts: how much is free, which a card takes a while to say the first time
  void begin() { busy([this] { measure(); }, [] {}); }

private:
  static std::string text(const uint8_t* p, size_t n) {
    std::string s;
    for (size_t i = 0; i < n && p[i]; ++i) s += static_cast<char>(p[i]);
    return s;
  }
  void drop() {
    receiving = false;
    Bytes().swap(coming);
  }
  void close() {
    opened = false;
    Bytes().swap(reading);
  }
  void busy(std::function<void()> work, std::function<void()> after) {
    job.set(std::move(work), std::move(after));
    worker.give(job);
  }
  void measure() {
    const bool there = disk.there();
    room.store(there ? disk.freeBytes() : 0), present.store(there);
  }

  // Answered at once, whatever is being done
  void about(MidiOut& out) {
    w.begin(cmd::ABOUT);
    w.u7(present.load() ? 1 : 0);
    w.u7(receiving ? 1 : 0);
    w.u7(job.idle() ? 0 : 1);
    w.u21(nextSeq);
    w.u21(largest);
    w.u32(room.load());
    send(out);
  }

  // A folder's files and folders from the `from`th on, as many as a message holds. It is read at its first part and kept
  // for the rest, so a list is of one moment.
  void list(uint16_t from, const std::string& path, MidiOut& out) {
    if (!job.idle()) return nak(out, cmd::LIST_REQ, R_STATE);
    if (!pathFits(path, true)) return nak(out, cmd::LIST_REQ, proto::NAK_RANGE);
    if (from > 0 && path == listedAt) return say(from, out);
    struct Read {
      bool ok = false;
      std::vector<Entry> all;
    };
    auto r = std::make_shared<Read>();
    MidiOut* to = &out;
    busy([this, r, path] { r->ok = disk.there() && disk.list(path, r->all); },
         [this, r, path, from, to] {
           listed.clear(), listedAt.clear(), leftOut = 0;
           if (!r->ok) return nak(*to, cmd::LIST_REQ, R_NONE);
           for (Entry& e : r->all) {
             if (e.name[0] == '.') continue;  // (the device's own)
             if (nameFits(e.name) && path.size() + 1 + e.name.size() <= LONGEST_PATH) listed.push_back(std::move(e));
             else if (leftOut < 0x7F) ++leftOut;
           }
           listedAt = path;
           say(from, *to);
         });
  }
  void say(uint16_t from, MidiOut& out) {
    size_t bytes = 0, to = from;
    for (; to < listed.size() && to - from < 0x7F; ++to) {
      const size_t more = 1 + 5 + listed[to].name.size() + 1;
      if (bytes + more > SysExWriter::CAP - 16) break;
      bytes += more;
    }
    w.begin(cmd::LIST);
    w.u7(to >= listed.size() ? 1 : 0);
    w.u7(leftOut);
    w.u7(static_cast<uint8_t>(to > from ? to - from : 0));
    for (size_t i = from; i < to; ++i) {
      w.u7(listed[i].folder ? 1 : 0);
      w.u32(listed[i].size);
      w.str(listed[i].name.c_str());
    }
    send(out);
  }

  void open(const std::string& path, MidiOut& out) {
    if (!job.idle()) return nak(out, cmd::OPEN, R_STATE);
    if (!pathFits(path)) return nak(out, cmd::OPEN, proto::NAK_RANGE);
    close();
    struct Read {
      uint8_t reason = 0;
      Bytes all;
    };
    auto r = std::make_shared<Read>();
    MidiOut* to = &out;
    busy(
        [this, r, path] {
          uint32_t size = 0;
          if (!disk.there() || !disk.size(path, size)) r->reason = R_NONE;
          else if (size > largest) r->reason = R_SIZE;
          else if (!disk.read(path, r->all)) r->reason = R_KEPT;
        },
        [this, r, to] {
          if (r->reason) return nak(*to, cmd::OPEN, r->reason);
          reading = std::move(r->all), opened = true;
          w.begin(cmd::OPENED);
          w.u21(static_cast<uint32_t>(reading.size()));
          w.u32(hashOf(reading.data(), reading.size()));
          send(*to);
        });
  }

  void part(uint32_t k, MidiOut& out) {
    if (!opened) return nak(out, cmd::PART_REQ, R_STATE);
    const size_t at = static_cast<size_t>(k) * CHUNK;
    if (at >= reading.size()) return nak(out, cmd::PART_REQ, proto::NAK_RANGE);
    const size_t n = reading.size() - at < CHUNK ? reading.size() - at : CHUNK;
    uint8_t packed[CHUNK + CHUNK / 7 + 1];
    const size_t m = ota::pack7(reading.data() + at, n, packed, sizeof(packed));
    w.begin(cmd::PART);
    w.u21(k);
    for (size_t i = 0; i < m; ++i) w.put(packed[i]);
    send(out);
  }

  void begin(const uint8_t* p, size_t n, MidiOut& out) {
    // size(u21) hash(u32) path 00
    if (n < 3 + 5 + 2) return nak(out, cmd::BEGIN, proto::NAK_RANGE);
    const std::string path = text(p + 8, n - 8);
    // (the file being received begun again: its sender lost its way, and starts over)
    if (!job.idle() || (receiving && path != pathTo)) return nak(out, cmd::BEGIN, R_STATE);
    drop();
    if (!pathFits(path)) return nak(out, cmd::BEGIN, proto::NAK_RANGE);
    size = ota::rd21(p);
    if (size == 0 || size > largest) return nak(out, cmd::BEGIN, R_SIZE);
    if (!present.load()) return nak(out, cmd::BEGIN, R_KEPT);
    hash = ota::rd32(p + 3);
    pathTo = path;
    coming.reserve(size);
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
    if (coming.size() + got > size) return drop(), nak(out, cmd::DATA, R_SIZE);
    coming.insert(coming.end(), buf, buf + got);
    ++nextSeq;
    w.begin(cmd::DATA_ACK);
    w.u21(nextSeq);
    send(out);
  }

  void end(MidiOut& out) {
    if (!receiving) return nak(out, cmd::END, R_STATE);
    if (coming.size() != size) return drop(), nak(out, cmd::END, R_SIZE);
    struct Write {
      uint8_t reason = 0;
      std::string path, why;
      uint32_t hash = 0;
      Bytes all;
    };
    auto r = std::make_shared<Write>();
    r->path = pathTo, r->hash = hash, r->all = std::move(coming);
    drop();
    MidiOut* to = &out;
    busy(
        [this, r] {
          if (hashOf(r->all.data(), r->all.size()) != r->hash) r->reason = R_HASH;
          else if (!keeper.reads(r->path, r->all, r->why)) r->reason = R_UNREADABLE;
          else if (!disk.there() || !disk.write(r->path, r->all)) r->reason = R_KEPT;
          measure();
        },
        [this, r, to] {
          if (r->reason) return nak(*to, cmd::END, r->reason, r->why);
          listedAt.clear();
          keeper.changed(r->path, r->all);
          ack(*to, cmd::END);
        });
  }

  // (one that isn't there is erased already)
  void erase(const std::string& path, MidiOut& out) {
    if (!job.idle() || receiving) return nak(out, cmd::ERASE, R_STATE);
    if (!pathFits(path)) return nak(out, cmd::ERASE, pathFits(path, true) ? proto::NAK_READONLY : proto::NAK_RANGE);
    auto ok = std::make_shared<bool>(false);
    MidiOut* to = &out;
    busy(
        [this, ok, path] {
          *ok = disk.there() && disk.erase(path);
          measure();
        },
        [this, ok, path, to] {
          if (!*ok) return nak(*to, cmd::ERASE, R_KEPT);
          listedAt.clear();
          keeper.erased(path);
          ack(*to, cmd::ERASE);
        });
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

  Disk& disk;
  Keeper& keeper;
  Worker& worker;
  const char* const* folders;
  uint8_t folderCount;
  uint32_t largest;  // the bytes a file may have on this device
  Job job;
  SysExWriter w;
  std::atomic<uint32_t> room{0};
  std::atomic<bool> present{false};
  bool receiving = false, opened = false, active = false;
  std::string pathTo, listedAt;
  uint32_t size = 0, hash = 0, nextSeq = 0, lastMs = 0;
  uint8_t leftOut = 0;
  Bytes coming, reading;
  std::vector<Entry> listed;
};

}  // namespace mc::files
