#pragma once
// fifth's card reached by a host, by path (lib microcell/files/files.h, docs/control-protocol.md "Files"): its songs and sets,
// patterns, patches, touch presets and layout (lib brain/card_files.h says which folders and what reads each). A task of
// its own does what takes the card's time, below everything that plays: the brain's task reads the messages and answers
// them, and never waits for the card.
// Not here: the slots of cells instruments (/cells), which have a protocol of their own (cells/slots.h) that the same
// task serves, and what fifth keeps for itself (/songs/.playing/: a name with a dot first is never named to a host).
#include <memory>
#include <string>

#include <microcell/brain/card_files.h>
#include <microcell/files/disk_fs.h>
#include <microcell/files/files.h>
#include <microcell/files/worker_esp.h>

#include "card.h"
#include "sets.h"

namespace fifth::cardfiles {

inline mc::files::TaskWorker worker;
inline mc::files::FsDisk disk([] { return card::fs(); }, [] { return card::freeBytes(); });

class Keeper : public mc::files::Keeper {
public:
  // Touch presets that arrived, played from now on; the rest is read as it is loaded, and a layout at the next start
  void (*presets)(const mc::brain::TouchPreset* all) = nullptr;
  bool reads(const std::string& path, const mc::files::Bytes& data, std::string& why) override { return mc::brain::card::reads(path, data, why); }
  void changed(const std::string& path, const mc::files::Bytes& data) override {
    if (!presets || path != sets::TOUCH) return;
    auto all = std::make_unique<mc::brain::TouchPreset[]>(mc::brain::TOUCH_PRESET_COUNT);
    std::string err;
    if (mc::brain::readTouchPresets(std::string(data.begin(), data.end()), all.get(), err)) presets(all.get());
  }
  void erased(const std::string& path) override {
    if (presets && path == sets::TOUCH) presets(mc::brain::TOUCH_DEFAULTS);
  }
};
inline Keeper keeper;
inline mc::files::Files files(disk, keeper, worker, mc::brain::card::folders(), mc::brain::card::KIND_COUNT);

// Before a message is answered. Core 1, taking turns with the screen's loop; the readers of a
// song and a face take the stack.
inline bool begin() { return worker.begin("card", 12 * 1024, 1, 1); }

}  // namespace fifth::cardfiles
