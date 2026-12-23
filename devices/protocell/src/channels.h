#pragma once
// Which instrument a MIDI channel plays. Channel 1's is the device's own (cells.instrument); another channel given a
// program has an instrument of its own, on one of PARTS engines, and one without plays channel 1's. A program for which
// no engine is left is refused: no channel loses its own to it. And how loud each channel's own is, and what its
// notes pass first, whether it has one now or not. While a whole play is chosen (plays.h) its parts have the engines
// instead, each on the channel the play says, and all of this waits. Set by any task, read by any. Pure.
#include <atomic>
#include <cstdint>

#include "controls.h"

namespace protocell {

class Channels {
public:
  Channels() {
    for (auto& p : programs) p = AS_CHANNEL_1;
    for (auto& p : parts) p = 0;
    for (auto& l : levels) l = 1;
    for (auto& p : processors) p = 0;
    for (auto& p : patterns) p = 0;
    for (auto& r : runs) r = RUN_TRIGGER;
    for (auto& c : transposes) c = TRANSPOSE_BEAT;
    programs[0] = 0;
  }
  // Channel `ch` (1 to 16) given a program, or AS_CHANNEL_1; false where every engine is taken
  bool set(int ch, uint8_t program) {
    if (ch < 1 || ch > 16) return false;
    if (ch == 1) return program < AS_CHANNEL_1 && (programs[0] = program, true);
    if (program >= AS_CHANNEL_1) {
      parts[ch - 1] = 0, programs[ch - 1] = AS_CHANNEL_1;
      return true;
    }
    if (!parts[ch - 1]) {
      int free = 1;
      while (free < PARTS && channelOf(free)) ++free;
      if (free == PARTS) return false;
      parts[ch - 1] = static_cast<uint8_t>(free);
    }
    programs[ch - 1] = program;
    return true;
  }
  uint8_t program(int ch) const { return programs[ch - 1]; }
  // The engine channel `ch` plays
  int partOf(int ch) const {
    if (!whole) return ch < 1 || ch > 16 ? 0 : parts[ch - 1].load();
    for (int part = 1; part < PARTS; ++part)
      if (played[part] == ch) return part;
    return 0;
  }
  // The channel that has engine `part` for its own; 0: none
  int channelOf(int part) const {
    if (whole) return played[part];
    if (part == 0) return 1;
    for (int ch = 2; ch <= 16; ++ch)
      if (parts[ch - 1] == part) return ch;
    return 0;
  }
  // What engine `part` is to have loaded; -1: nothing
  int programOf(int part) const {
    if (whole) return played[part] ? firstOf + part : -1;
    const int ch = channelOf(part);
    const uint8_t p = ch ? programs[ch - 1].load() : AS_CHANNEL_1;
    return p < AS_CHANNEL_1 ? p : -1;
  }

  // Channel `ch`'s level, 0 to 1 as a fader stands
  void setLevel(int ch, float v) {
    if (ch >= 1 && ch <= 16) levels[ch - 1] = v;
  }
  float level(int ch) const { return ch < 1 || ch > 16 ? 1 : levels[ch - 1].load(); }
  // What engine `part` is mixed at: its channel's level, squared as the volume is heard
  float gainOf(int part) const {
    const float v = level(channelOf(part));
    return whole ? v * v * gains[part] : v * v;
  }

  // A whole play's parts given the engines: the channel of each (0: it has none), its gain in the play, and the number
  // its instrument goes by, the first's (loader.h). Until ends().
  void plays(const uint8_t (&channel)[PARTS], const float (&gain)[PARTS], int first) {
    for (int p = 0; p < PARTS; ++p) played[p] = channel[p], gains[p] = gain[p];
    firstOf = first, whole = true;
  }
  void ends() { whole = false; }
  bool playing() const { return whole; }

  // What channel `ch`'s notes pass before its instrument (controls.h Processing), kept while it has none of its own
  void setProcessor(int ch, uint8_t v) {
    if (ch >= 1 && ch <= 16) processors[ch - 1] = v;
  }
  uint8_t processor(int ch) const { return ch < 1 || ch > 16 ? 0 : processors[ch - 1].load(); }
  // Which of the bank's patterns it plays, 1 to PATTERNS; 0: its own
  void setPattern(int ch, uint8_t v) {
    if (ch >= 1 && ch <= 16) patterns[ch - 1] = v;
  }
  uint8_t pattern(int ch) const { return ch < 1 || ch > 16 ? 0 : patterns[ch - 1].load(); }
  // How it is handed the keys held (controls.h RunBy, ChangeAt)
  void setRun(int ch, uint8_t v) {
    if (ch >= 1 && ch <= 16) runs[ch - 1] = v;
  }
  uint8_t run(int ch) const { return ch < 1 || ch > 16 ? 0 : runs[ch - 1].load(); }
  void setTranspose(int ch, uint8_t v) {
    if (ch >= 1 && ch <= 16) transposes[ch - 1] = v;
  }
  uint8_t transpose(int ch) const { return ch < 1 || ch > 16 ? 0 : transposes[ch - 1].load(); }
  // And what engine `part`'s do: its channel's, as a slot (controls.h processorSlot); 0: nothing
  // while a whole play is chosen, whose notes are worked out already
  uint16_t processorOf(int part) const { return whole ? 0 : processorSlot(channelOf(part), processor(channelOf(part)), pattern(channelOf(part))); }

private:
  std::atomic<uint8_t> programs[16], parts[16], processors[16], patterns[16], runs[16], transposes[16];
  std::atomic<float> levels[16];
  std::atomic<bool> whole{false};
  std::atomic<uint8_t> played[PARTS] = {};
  std::atomic<float> gains[PARTS] = {};
  std::atomic<int> firstOf{0};
};

}  // namespace protocell
