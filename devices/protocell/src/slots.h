#pragma once
// The slots a host fills over SysEx (lib microcell/cells/library.h): cells instruments kept in the `library` partition
// (LittleFS, partitions.csv) as programs
// SLOT_FIRST to 127, after those the firmware carries, and played without the host.
// Everything here runs on the loop. Storing one stops the sound for a moment, as every flash write does.
#include <LittleFS.h>
#include <microcell/cells/library.h>
#include <microcell/cells/shelf_fs.h>
#include <microcell/cells/steps.h>
#include <microcell/rt/memory.h>

#include <functional>
#include <map>

#include "clock.h"
#include "controls.h"
#include "loader.h"
#include "plays.h"
#include "processors.h"

namespace protocell::slots {

inline uint32_t freeBytes() {
  const size_t used = LittleFS.usedBytes(), all = LittleFS.totalBytes();
  return static_cast<uint32_t>(all > used ? all - used : 0);
}
inline mc::cells::library::FsShelf shelf(LittleFS, "/cells/instruments", SLOT_FIRST, PROGRAM_LAST, freeBytes);

// The processors' slots beside them (controls.h processorSlot). One a host sends is heard at once and kept in the flash
// once nothing sounds (keep()): a sequence is changed as it plays, and every flash write is heard.
class Shelves : public mc::cells::library::Shelf {
public:
  using Entry = mc::cells::library::Entry;
  std::function<uint16_t(int)> playedBy;  // the slot a channel plays: its own, or one of the patterns
  // A channel's slot is whichever it plays, so whoever writes its steps writes what is heard
  uint16_t of(uint16_t s) const { return s > PROCESSOR_OF && s <= PROCESSOR_OF + 16 && playedBy ? playedBy(s - PROCESSOR_OF) : s; }
  // `moved`: how many programs further the slots start than when this was last kept (0 but once after an update)
  bool begin(uint8_t& moved) {
    static const char* const FIRST = "/cells/first";  // the first slot's program, as last kept; without the file it was 8
    uint8_t was = 8;
    if (File f = LittleFS.open(FIRST, FILE_READ)) was = static_cast<uint8_t>(f.read()), f.close();
    moved = was < SLOT_FIRST ? SLOT_FIRST - was : 0;
    if (moved) shelf.move(was, moved);
    if (!shelf.begin() || !files.begin() || !wholes.begin()) return false;
    if (was != SLOT_FIRST)
      if (File f = LittleFS.open(FIRST, FILE_WRITE)) f.write(SLOT_FIRST), f.close();
    return true;
  }
  uint16_t first() const override { return shelf.first(); }
  uint16_t last() const override { return shelf.last(); }
  bool takes(uint16_t s) const override { return s <= last() ? s >= first() : (s > PROCESSOR_OF && s <= LAST) || (whole(s) && s <= WHOLE_OF + WHOLES); }
  bool fixed(uint16_t s) const override { return s < first() || own(s); }
  const Entry* find(uint16_t s) const override {
    if (s <= last()) return shelf.find(s);
    if (whole(s)) return wholes.find(s);
    if (own(s)) return entryOf(s);
    const uint16_t at = of(s);
    const auto it = waiting.find(at);
    const Entry* e = it != waiting.end() ? &it->second.entry : files.find(at);
    if (!e || at == s) return e;
    static Entry said[16];  // (under the number it was asked for by)
    Entry& as = said[s - PROCESSOR_OF - 1];
    return as = *e, as.slot = s, &as;
  }
  const Entry* from(uint16_t s) const override {
    if (s <= last()) return shelf.from(s);
    for (; s <= LAST; ++s)
      if (const Entry* e = s > PROCESSOR_OWN ? find(s) : nullptr) return e;
    return wholes.from(s);
  }
  bool read(uint16_t s, std::vector<uint8_t>& code) override {
    if (s <= last()) return shelf.read(s, code);
    if (whole(s)) return wholes.read(s, code);
    if (own(s)) return code.assign(instruments::EMPTY_SEQUENCER, instruments::EMPTY_SEQUENCER + sizeof(instruments::EMPTY_SEQUENCER)), true;
    s = of(s);
    const auto it = waiting.find(s);
    return it != waiting.end() ? (code = it->second.code, true) : files.read(s, code);
  }
  bool write(uint16_t s, const std::string& name, const std::vector<uint8_t>& code) override {
    if (s <= last()) return shelf.write(s, name, code);
    if (whole(s)) return wholes.write(s, name, code);
    s = of(s);
    Waiting& w = waiting[s];
    w.code = code;
    w.entry = {s, static_cast<uint32_t>(code.size()), mc::cells::library::hashOf(code.data(), code.size()), name};
    return true;
  }
  bool erase(uint16_t s) override {
    if (s <= last()) return shelf.erase(s);
    if (whole(s)) return wholes.erase(s);
    s = of(s), waiting.erase(s);
    return files.erase(s);
  }
  uint32_t freeBytes() override { return shelf.freeBytes(); }
  // One of those waiting written to the flash; nothing where none is. The log says one that can't be.
  void keep() {
    if (waiting.empty()) return;
    const auto it = waiting.begin();
    if (!files.write(it->first, it->second.entry.name, it->second.code)) mc::logPrintf("library: %s %u can't be kept, it is gone at the next start", it->first > PATTERN_OF ? "pattern" : "the processor of channel", it->first - (it->first > PATTERN_OF ? PATTERN_OF : PROCESSOR_OF));
    else waiting.erase(it);
  }

private:
  static constexpr uint16_t LAST = PATTERN_OF + PATTERNS;
  static bool whole(uint16_t s) { return s > WHOLE_OF; }
  struct Waiting {
    Entry entry;
    std::vector<uint8_t> code;
  };
  mc::cells::library::FsShelf files{LittleFS, "/cells/processors", PROCESSOR_OF + 1, LAST, slots::freeBytes};
  mc::cells::library::FsShelf wholes{LittleFS, "/cells/plays", WHOLE_OF + 1, WHOLE_OF + WHOLES, slots::freeBytes};
  std::map<uint16_t, Waiting> waiting;
  static bool own(uint16_t s) { return s == PROCESSOR_EMPTY; }
  static const Entry* entryOf(uint16_t s) {
    static const Entry e{s, sizeof(instruments::EMPTY_SEQUENCER), mc::cells::library::hashOf(instruments::EMPTY_SEQUENCER, sizeof(instruments::EMPTY_SEQUENCER)), PROCESSORS[PROCESS_SEQUENCER]};
    return &e;
  }
};
inline Shelves shelves;

// False where the partition can't be used (the log says so); an empty one is formatted, which takes seconds
inline uint8_t moved = 0;  // since the last start, how much further the slots begin: a program kept is that much further too
inline bool begin() {
  if (LittleFS.begin(true, "/library", 4, "library") && shelves.begin(moved)) return true;
  mc::logPrintf("library: its partition can't be used, no slots");
  return false;
}

inline bool holds(int program) { return program >= 0 && (program < SLOT_FIRST || shelf.find(static_cast<uint16_t>(program))); }

inline std::string nameOf(int program) {
  if (program >= 0 && program < SLOT_FIRST) return instruments::NAMES[program];
  if (program >= plays::PROGRAMS) return "a whole play's";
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
  if (p.program >= plays::PROGRAMS) return void(plays::find(p));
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
  bool plays(uint16_t slot, const std::vector<uint8_t>& code, std::string& why) override {
    if (slot > WHOLE_OF) return plays::check(code, why);
    if (slot > PROGRAM_LAST) return mc::cells::Processor::check(code.data(), code.size(), why);
    auto in = std::make_unique<mc::cells::Instrument>();
    if (in->check(code.data(), code.size())) return true;
    why = in->why();
    return false;
  }
  void playing(mc::cells::library::Playing& out, int channel) override {
    using P = mc::cells::library::Playing;
    const int part = partOf(channel);
    // (a channel with a processor: where that is, which starts with its keys)
    // (a whole play: where the clock is, which it starts with)
    const int32_t at = processors::on(part) ? processors::places[part].p->heard() : clock::position.load();
    out.clocked = true, out.running = at >= 0, out.ticks = at >= 0 ? static_cast<uint32_t>(at) : 0;
    if (loader::busy(part)) return void(out.state = P::Building);
    const loader::Loaded& l = loader::loaded[part];
    if (l.index < 0) return;
    out.state = l.error.empty() ? P::Ready : P::Refused;
    out.program = static_cast<uint16_t>(l.index >= plays::PROGRAMS ? WHOLE_OF + plays::slot : l.index), out.name = l.name, out.why = l.error, out.kit = l.kit;
    // (channel 1's knobs are controls; the others' are turned by their CCs)
    for (int k = 0; k < l.knobCount; ++k) out.knobs.push_back({l.knobs[k], part ? P::BY_CC : static_cast<uint16_t>(N_KNOB + k), knob(part, k)});
    if (l.kit) out.drums.assign(l.notes, l.notes + l.noteCount);
  }
  bool busy() override { return measuring && measuring(); }
  void changed(uint16_t slot) override {
    if (slot > WHOLE_OF) return plays::renew(static_cast<uint8_t>(slot - WHOLE_OF));
    if (slot > PROGRAM_LAST) return processors::renew(shelves.of(slot));
    if (shelf.find(slot)) loader::renew(slot);  // (one erased plays on until another is chosen)
  }
};
// A processor's name and bytecode, for its place: the empty sequencer where nothing was sent
inline std::string findProcessor(uint16_t slot, std::vector<uint8_t>& code) {
  code.clear();
  if (!shelves.find(slot)) slot = PROCESSOR_EMPTY;
  const mc::cells::library::Entry* e = shelves.find(slot);
  if (e && !shelves.read(slot, code)) code.clear();
  return e ? e->name : "";
}

// A step of a channel's sequence changed here, not by a host: `change` on its steps, false where that changes nothing.
// Heard as one a host sends is, and read back by it as such. Empty, or why not.
template <typename Change>
inline std::string edit(int channel, Change&& change) {
  std::vector<uint8_t> code;
  const uint16_t slot = static_cast<uint16_t>(PROCESSOR_OF + channel);
  const std::string name = findProcessor(slot, code);
  mc::rt::memory::toPsram(true);
  mc::cells::steps::Editor editor;
  auto s = std::make_unique<mc::cells::steps::Sequence>();
  std::vector<uint8_t> next;
  bool changed = false;
  if (editor.read(code, *s) && (changed = change(*s))) next = editor.write(code, *s);
  mc::rt::memory::toPsram(false);
  if (!editor.error().empty()) return editor.error();
  if (changed && next != code) shelves.write(slot, name, next), processors::renew(shelves.of(slot));
  return "";
}

// The pattern a button takes a channel to: the next that has something, round by the channel's own, and one with nothing
// on it yet
inline uint8_t nextPattern(uint8_t p) {
  const auto has = [](int k) { return shelves.find(static_cast<uint16_t>(PATTERN_OF + k)) != nullptr; };
  int fresh = 1;
  while (fresh <= PATTERNS && has(fresh)) ++fresh;
  for (int k = p + 1; k <= PATTERNS; ++k)
    if (k == fresh || has(k)) return static_cast<uint8_t>(k);
  return 0;
}

// The next whole play that is there, 0 past the last
inline uint8_t wholeAfter(uint8_t w) {
  while (++w <= WHOLES)
    if (shelves.find(static_cast<uint16_t>(WHOLE_OF + w))) return w;
  return 0;
}

inline Player player;
inline mc::cells::library::Library library(shelves, player, CELLS_DECL.bytecode, CELLS_DECL.dictionary);

}  // namespace protocell::slots
