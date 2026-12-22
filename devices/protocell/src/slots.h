#pragma once
// The slots a host fills over SysEx (lib microcell/cells/library.h): cells instruments kept in the `library` partition
// (LittleFS, partitions.csv) as programs 8 to 127, after those the firmware carries, and played without the host.
// Everything here runs on the loop. Storing one stops the sound for a moment, as every flash write does.
#include <LittleFS.h>
#include <microcell/cells/library.h>
#include <microcell/cells/shelf_fs.h>

#include <functional>

#include "controls.h"
#include "loader.h"

namespace protocell::slots {

inline uint32_t freeBytes() {
  const size_t used = LittleFS.usedBytes(), all = LittleFS.totalBytes();
  return static_cast<uint32_t>(all > used ? all - used : 0);
}
inline mc::cells::library::FsShelf shelf(LittleFS, "/cells/instruments", SLOT_FIRST, PROGRAM_LAST, freeBytes);

// False where the partition can't be used (the log says so); an empty one is formatted, which takes seconds
inline bool begin() {
  if (LittleFS.begin(true, "/library", 4, "library") && shelf.begin()) return true;
  mc::logPrintf("library: its partition can't be used, no slots");
  return false;
}

inline bool holds(int program) { return program >= 0 && (program < SLOT_FIRST || shelf.find(static_cast<uint16_t>(program))); }

inline std::string nameOf(int program) {
  if (program >= 0 && program < SLOT_FIRST) return instruments::NAMES[program];
  const mc::cells::library::Entry* e = shelf.find(static_cast<uint16_t>(program));
  return e ? e->name : "an empty slot";
}

// The next program that holds something, round
inline int after(int program) {
  do program = program >= PROGRAM_LAST ? 0 : program + 1;
  while (!holds(program));
  return program;
}

// A program's bytecode, for the loader
inline void find(loader::Piece& p) {
  p.name = nameOf(p.program);
  if (p.program < SLOT_FIRST) p.code.assign(instruments::BYTECODE[p.program].data, instruments::BYTECODE[p.program].data + instruments::BYTECODE[p.program].size);
  else if (!shelf.read(static_cast<uint16_t>(p.program), p.code)) p.code.clear();
}

// What plays them, as the library asks
class Player : public mc::cells::library::Player {
public:
  std::function<bool()> measuring;
  std::function<int(int)> partOf;               // the part a channel plays
  std::function<uint16_t(int, int)> knob;  // a part's knob k as the protocol says its value

  uint8_t profile() const override { return CELLS_DECL.profile; }
  uint8_t voices() const override { return CELLS_DECL.voices; }
  bool plays(const std::vector<uint8_t>& code, std::string& why) override {
    auto in = std::make_unique<mc::cells::Instrument>();
    if (in->check(code.data(), code.size())) return true;
    why = in->why();
    return false;
  }
  void playing(mc::cells::library::Playing& out, int channel) override {
    using P = mc::cells::library::Playing;
    const int part = partOf(channel);
    if (loader::busy(part)) return void(out.state = P::Building);
    const loader::Loaded& l = loader::loaded[part];
    if (l.index < 0) return;
    out.state = l.error.empty() ? P::Ready : P::Refused;
    out.program = static_cast<uint16_t>(l.index), out.name = l.name, out.why = l.error, out.kit = l.kit;
    // (channel 1's knobs are controls; the others' are turned by their CCs)
    for (int k = 0; k < l.knobCount; ++k) out.knobs.push_back({l.knobs[k], part ? P::BY_CC : static_cast<uint16_t>(N_KNOB + k), knob(part, k)});
    if (l.kit) out.drums.assign(l.notes, l.notes + l.noteCount);
  }
  bool busy() override { return measuring && measuring(); }
  void changed(uint16_t slot) override {
    if (shelf.find(slot)) loader::renew(slot);  // (one erased plays on until another is chosen)
  }
};
inline Player player;
inline mc::cells::library::Library library(shelf, player, CELLS_DECL.bytecode, CELLS_DECL.dictionary);

}  // namespace protocell::slots
