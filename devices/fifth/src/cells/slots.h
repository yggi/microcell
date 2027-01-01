#pragma once
// The slots a host fills over SysEx (lib microcell/cells/library.h, docs/control-protocol.md "Cells"): cells instruments
// kept on the card as /cells/<slot>.celb, programs SLOT_FIRST to PROGRAM_LAST of the Cells route's bank, after the
// built-in ones, and played without the host. cell-universe's Slots and "Send to a device" reach them, as protocell's,
// from the manifest's "cells" (controls.h). The protocol is the library's alone, so cell-universe's transcript
// (test/test_cells_library) is what fifth answers too.
// A piece is kept by the card's task (card_task.h): a write takes a card tens of ms, and the brain's task, which reads
// the configuration cable, reads the controller and the screen too. Its slot is noted on the brain's task, which alone
// reads what the slots are.
// Lifted from devices/protocell/src/slots.h @ f291246 (its Player), without its processors, patterns and whole plays.
// Plan: https://claude.ai/artifact/MqCz6FCcKjcT17EAww9Ztj, step 2.
#include <microcell/cells/instrument.h>
#include <microcell/cells/library.h>
#include <microcell/cells/processor.h>
#include <microcell/cells/shelf_fs.h>

#include <memory>
#include <string>
#include <vector>

#include "../card.h"
#include "../controls.h"
#include "sound.h"

namespace fifth::cells::slots {

namespace detail {
// (made once the card is mounted: an FsShelf holds its file system)
inline std::unique_ptr<mc::cells::library::FsShelf> shelf;
}  // namespace detail

// What a library asks of the slots while no card is mounted: none there, and none can be written
class NoCard : public mc::cells::library::Shelf {
public:
  uint16_t first() const override { return SLOT_FIRST; }
  uint16_t last() const override { return PROGRAM_LAST; }
  const mc::cells::library::Entry* find(uint16_t) const override { return nullptr; }
  const mc::cells::library::Entry* from(uint16_t) const override { return nullptr; }
  bool read(uint16_t, std::vector<uint8_t>&) override { return false; }
  bool write(uint16_t, const std::string&, const std::vector<uint8_t>&) override { return false; }
  bool erase(uint16_t) override { return false; }
  bool put(uint16_t, const std::string&, const std::vector<uint8_t>&) override { return false; }
  uint32_t freeBytes() override { return 0; }
};

// The card's slots, or none
class Shelves : public mc::cells::library::Shelf {
public:
  mc::cells::library::Shelf& at() const {
    static NoCard none;
    return detail::shelf ? static_cast<mc::cells::library::Shelf&>(*detail::shelf) : none;
  }
  uint16_t first() const override { return SLOT_FIRST; }
  uint16_t last() const override { return PROGRAM_LAST; }
  const mc::cells::library::Entry* find(uint16_t s) const override { return at().find(s); }
  const mc::cells::library::Entry* from(uint16_t s) const override { return at().from(s); }
  bool read(uint16_t s, std::vector<uint8_t>& code) override { return at().read(s, code); }
  bool write(uint16_t s, const std::string& name, const std::vector<uint8_t>& code) override { return at().write(s, name, code); }
  bool put(uint16_t s, const std::string& name, const std::vector<uint8_t>& code) override { return at().put(s, name, code); }
  bool note(uint16_t s, const std::string& name, const std::vector<uint8_t>& code) override { return at().note(s, name, code); }
  bool erase(uint16_t s) override { return at().erase(s); }
  uint32_t freeBytes() override { return at().freeBytes(); }
};
inline Shelves shelves;

// The slots on the card read; false where there is no card or the folder can't be made. Once, after the card mounts.
inline bool begin() {
  fs::FS* f = card::fs();
  if (!f) return false;
  detail::shelf = std::make_unique<mc::cells::library::FsShelf>(*f, "/cells", SLOT_FIRST, PROGRAM_LAST, [] {
    const uint64_t n = card::freeBytes();
    return static_cast<uint32_t>(n > UINT32_MAX ? UINT32_MAX : n);
  });
  if (detail::shelf->begin()) return true;
  detail::shelf.reset();
  return false;
}

// Program `n`'s name: a built-in one's, a slot's, or ""
inline std::string nameOf(int n) {
  if (n >= 0 && n < instruments::COUNT) return instruments::SEEDS[n].id;
  const mc::cells::library::Entry* e = n >= SLOT_FIRST && n <= PROGRAM_LAST ? shelves.find(static_cast<uint16_t>(n)) : nullptr;
  return e ? e->name : "";
}

// Whether program `n` is the very bytecode that hashes to `hash`
inline bool isCode(int n, uint32_t hash) {
  if (n >= 0 && n < instruments::COUNT) return mc::cells::library::hashOf(instruments::SEEDS[n].bytecode, instruments::SEEDS[n].size) == hash;
  const mc::cells::library::Entry* e = n >= SLOT_FIRST && n <= PROGRAM_LAST ? shelves.find(static_cast<uint16_t>(n)) : nullptr;
  return e && e->hash == hash;
}

// The program that plays instrument `name` now, `hint` first (where a patch had it), then the built-in ones, then the
// slots; -1 where none does. With `hash`, only one of that bytecode: another may have the name.
inline int programOf(const std::string& name, int hint, const uint32_t* hash = nullptr) {
  if (name.empty()) return hint;
  const auto is = [&](int n) { return nameOf(n) == name && (!hash || isCode(n, *hash)); };
  if (is(hint)) return hint;
  for (int n = 0; n < instruments::COUNT; ++n)
    if (is(n)) return n;
  for (int n = SLOT_FIRST; n <= PROGRAM_LAST; ++n)
    if (is(n)) return n;
  return -1;
}

// The slot that holds processor `name` now, `was` first; -1 where none does. With `hash`, only one of that bytecode.
inline int slotOf(const std::string& name, int was, const uint32_t* hash = nullptr) {
  const auto is = [&](int n) { return n >= SLOT_FIRST && nameOf(n) == name && (!hash || isCode(n, *hash)); };
  if (is(was)) return was;
  for (int n = SLOT_FIRST; n <= PROGRAM_LAST; ++n)
    if (is(n)) return n;
  return -1;
}

// Program `n`'s bytecode and name, for the loader (sound.h); false where there is none
inline bool find(int n, std::vector<uint8_t>& code, std::string& name) {
  code.clear();
  if (n >= 0 && n < instruments::COUNT) {
    const auto& seed = instruments::SEEDS[n];
    return code.assign(seed.bytecode, seed.bytecode + seed.size), name = seed.id, true;
  }
  const mc::cells::library::Entry* e = n >= SLOT_FIRST && n <= PROGRAM_LAST ? shelves.find(static_cast<uint16_t>(n)) : nullptr;
  if (!e) return false;
  name = e->name;
  return shelves.read(e->slot, code);
}

// What plays them, as the library asks
class Player : public mc::cells::library::Player {
public:
  const Router* router = nullptr;
  // The track that plays `channel` on the Cells route (its knobs are that track's controls), -1 none
  int (*trackOf)(int channel) = nullptr;

  uint8_t profile() const override { return CELLS_DECL.profile; }
  uint8_t voices() const override { return CELLS_DECL.voices; }
  // An instrument, or a processor a track's chain may play (chains.h)
  bool plays(uint16_t, const std::vector<uint8_t>& code, std::string& why) override {
    auto in = std::make_unique<mc::cells::Instrument>();
    if (in->check(code.data(), code.size())) return true;
    std::string notProcessor;
    if (mc::cells::Processor::check(code.data(), code.size(), notProcessor)) return true;
    why = in->why();
    return false;
  }
  void (*chained)(uint16_t slot) = nullptr;  // a slot written anew, for the chains that play it
  void playing(mc::cells::library::Playing& out, int channel) override {
    using P = mc::cells::library::Playing;
    const int part = router ? router->partOf(channel) : NONE;
    if (part == NONE) return;
    if (building.load(std::memory_order_acquire) == part) return void(out.state = P::Building);
    const Loaded& l = loaded[part];
    if (l.program < 0) return;
    out.state = l.error.empty() ? P::Ready : P::Refused;
    out.program = static_cast<uint16_t>(l.program), out.name = l.name, out.why = l.error;
    // (its knobs on the track's controls, 0x200 + 0x20 x track + k, at their values 0 to 127; a channel no track plays
    // has them by its CCs)
    const int t = trackOf ? trackOf(channel) : -1;
    for (size_t k = 0; k < l.knobs.size() && k < static_cast<size_t>(KNOBS); ++k) {
      const auto at = static_cast<uint16_t>(t >= 0 ? mc::brain::TRACK_KNOB_NRPN_BASE + mc::brain::TRACK_KNOB_NRPN_STRIDE * t + k : P::BY_CC);
      out.knobs.push_back({l.knobs[k], at, static_cast<uint16_t>(engines[part].knob(static_cast<int>(k)) * 127.0f + 0.5f)});
    }
  }
  void changed(uint16_t slot) override {
    renew(slot);
    if (chained) chained(slot);
  }  // (one erased plays on until another is chosen)
};
inline Player player;
inline mc::cells::library::Library library(shelves, player, CELLS_DECL.bytecode, CELLS_DECL.dictionary);

}  // namespace fifth::cells::slots
