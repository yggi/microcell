#pragma once
// A whole play, kept as one piece and played without a host: up to 16 parts, each an instrument of cells (its bytecode)
// and the notes it plays, already worked out (a score's, through whatever processors it had), with a level and the
// knobs it is played at. A device puts each part on an engine of its own and gives the notes to it as keys, so a part
// is played, turned, mixed and measured as an instrument under a hand is.
//
// The notes are a list, not a piece of cells: a part of 240 notes laid out by the planner (plan.h) held 480 KB on a
// computer, and four are to play at once in what a board has left of 2 MB. As a list they are 1 KB and need no planning.
//
// The bytes, numbers the lowest byte first:
//   "CPL1"; ticks a beat (2; a multiple of 24); the tempo in hundredths of a beat a minute (2); how long it is, in ticks
//   (4); flags (1: bit 0, it comes round); how many parts (1); then each part:
//     its channel, 1 to 16, no two the same (1); its level in 255ths (1); its name's length (1) and the name; how many
//     knobs (1), each its name's length (1), its name and where it stands in 255ths (1); the size of its instrument (2)
//     and that bytecode; the size of its notes (4) and those, in the order they start:
//       ticks since the last one started, key (1), velocity (1), how long in ticks
//     where the two times are 7 bits a byte, the lowest first, the top bit saying another follows.
//
// Play is read by one task and then only looked at; a Player is one task's, whoever sends its notes on. Pure.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../midi.h"

namespace mc::cells::play {

static constexpr int MOST_PARTS = 16;
static constexpr uint32_t CLOCK = 24;  // the clock's ticks a beat

struct Knob {
  std::string name;
  uint8_t value = 0;
};
struct Part {
  uint8_t channel = 1, level = 255;
  std::string name;
  std::vector<Knob> knobs;
  uint32_t code = 0, codeSize = 0;    // where its instrument is in the bytes
  uint32_t notes = 0, notesEnd = 0;   // and its notes
  uint32_t count = 0;                 // how many
};

class Play {
public:
  uint32_t ticks = 0;  // a beat
  float bpm = 120;
  uint32_t length = 0;
  bool loops = false;
  std::vector<Part> parts;

  // The bytes taken over and read whole; false, and why(), where they are no play or not a whole one
  bool read(std::vector<uint8_t> all) {
    bytes = std::move(all), at = 0, short_ = false;
    parts.clear(), why_.clear();
    if (bytes.size() < 14 || std::memcmp(bytes.data(), "CPL1", 4) != 0) return fail("it is no play this firmware reads");
    at = 4;
    ticks = number(2), bpm = static_cast<float>(number(2)) / 100, length = number(4), loops = number(1) & 1;
    const uint32_t count = number(1);
    if (!ticks || ticks % CLOCK || !(bpm > 0) || !length) return fail("its time makes no sense");
    if (!count || count > MOST_PARTS) return fail("it has no parts, or too many");
    uint32_t channels = 0;
    for (uint32_t k = 0; k < count && !short_; ++k) {
      Part p;
      p.channel = static_cast<uint8_t>(number(1)), p.level = static_cast<uint8_t>(number(1)), p.name = text();
      if (p.channel < 1 || p.channel > 16 || channels >> p.channel & 1) return fail("two of its parts are on one channel");
      channels |= 1u << p.channel;
      for (uint32_t n = number(1); n > 0 && !short_; --n) {
        Knob knob;
        knob.name = text(), knob.value = static_cast<uint8_t>(number(1));
        p.knobs.push_back(std::move(knob));
      }
      p.codeSize = number(2), p.code = skip(p.codeSize);
      const uint32_t size = number(4);
      p.notes = skip(size), p.notesEnd = p.notes + size;
      if (short_) break;
      uint32_t start = 0;
      for (uint32_t from = p.notes; from < p.notesEnd; ++p.count) {
        Note n;
        if (!next(from, p.notesEnd, n) || n.key > 127 || n.velocity < 1 || n.velocity > 127 || !n.length) return fail("a note of " + p.name + " can't be read");
        if (n.after >= length - start) return fail("a note of " + p.name + " starts after the end");
        start += n.after;
      }
      parts.push_back(std::move(p));
    }
    return short_ || at != bytes.size() ? fail("it isn't whole") : true;
  }
  const std::string& why() const { return why_; }
  const uint8_t* code(const Part& p) const { return bytes.data() + p.code; }

  struct Note {
    uint32_t after = 0, length = 0;
    uint8_t key = 0, velocity = 0;
  };
  // The note at `from`, which moves on past it; false past `end`
  bool next(uint32_t& from, uint32_t end, Note& n) const {
    if (!time(from, end, n.after) || end - from < 2) return false;
    n.key = bytes[from++], n.velocity = bytes[from++];
    return time(from, end, n.length);
  }

private:
  std::vector<uint8_t> bytes;
  size_t at = 0;
  bool short_ = false;
  std::string why_;

  bool fail(const std::string& why) { return parts.clear(), why_ = why, false; }
  uint32_t skip(uint32_t n) {
    const size_t from = at;
    if (bytes.size() - at < n) return short_ = true, 0;
    return at += n, static_cast<uint32_t>(from);
  }
  uint32_t number(uint32_t size) {
    const uint32_t from = skip(size);
    uint32_t v = 0;
    for (uint32_t k = 0; k < size && !short_; ++k) v |= static_cast<uint32_t>(bytes[from + k]) << 8 * k;
    return v;
  }
  std::string text() {
    const uint32_t n = number(1), from = skip(n);
    return short_ ? "" : std::string(bytes.begin() + from, bytes.begin() + from + n);
  }
  bool time(uint32_t& from, uint32_t end, uint32_t& v) const {
    v = 0;
    for (int k = 0; k < 4 && from < end; ++k) {
      const uint8_t b = bytes[from++];
      v |= static_cast<uint32_t>(b & 0x7F) << 7 * k;
      if (!(b & 0x80)) return true;
    }
    return false;
  }
};

// Plays one by a clock of 24 ticks a beat (engine/beat.h), each told a little ahead with its frame. Its messages are on
// each part's channel; `put(part, message, frame)` sends them, a frame before the start meaning at once.
class Player {
public:
  // Another play, or none; what sounds of the one before is let go
  template <typename Put>
  void use(const Play* p, Put&& put) {
    stop(put);
    play_ = p;
  }
  const Play* playing() const { return play_; }

  void tick(uint32_t n, double frame, double every) {
    if (!running || n != last + 1) {
      seek(n);
      for (int k = 0; k < sounding; ++k) sounds[k].until = std::min(sounds[k].until, static_cast<double>(n) * play_->ticks / CLOCK);
    }
    running = true, last = n, at = frame, per = every;
  }
  template <typename Put>
  void stop(Put&& put) {
    for (int k = 0; k < sounding; ++k) put(sounds[k].part, off(sounds[k]), -1);
    sounding = 0, running = false;
  }
  // Every note due before frame `until`, in order
  template <typename Put>
  void play(double until, Put&& put) {
    if (!running || !play_) return;
    const double perTick = per * CLOCK / play_->ticks, top = static_cast<double>(last) * play_->ticks / CLOCK;
    const double end = top + std::min((until - at) / perTick, static_cast<double>(play_->ticks) / CLOCK);
    for (;;) {
      int up = -1, down = -1;
      for (int k = 0; k < sounding; ++k)
        if (sounds[k].until < end && (up < 0 || sounds[k].until < sounds[up].until)) up = k;
      const int parts = static_cast<int>(play_->parts.size());
      for (int k = 0; k < parts; ++k)
        if (heads[k].there && heads[k].start < end && (down < 0 || heads[k].start < heads[down].start)) down = k;
      if (up < 0 && down < 0) return;
      const auto frame = [&](double tick) { return at + (tick - top) * perTick; };
      if (up >= 0 && (down < 0 || sounds[up].until <= heads[down].start)) {
        letGo(up, frame(sounds[up].until), put);
        continue;
      }
      const Head h = heads[down];
      advance(down);
      const double when = frame(h.start);
      // (the same key again: the one before it ends; no room for its end: the one that ends soonest does)
      int gives = -1;
      for (int k = 0; k < sounding; ++k)
        if (sounds[k].part == down && sounds[k].key == h.key) gives = k;
      if (gives < 0 && sounding == MOST)
        for (int k = gives = 0; k < sounding; ++k)
          if (sounds[k].until < sounds[gives].until) gives = k;
      if (gives >= 0) letGo(gives, when, put);
      put(down, MidiMsg::noteOn(play_->parts[static_cast<size_t>(down)].channel, h.key, h.velocity), when);
      sounds[sounding++] = {h.start + h.length, down, h.key};
    }
  }
  // It has come to its end, and nothing of it sounds
  bool over() const { return running && play_ && !play_->loops && !sounding && last * static_cast<uint64_t>(play_->ticks) >= static_cast<uint64_t>(play_->length) * CLOCK; }

private:
  static constexpr int MOST = 64;  // notes sounding at once, over all parts
  struct Head {  // a part's next note
    bool there = false;
    uint32_t from = 0;             // where the one after it is
    double lap = 0, start = 0;     // the ticks its lap starts at, and it does
    uint32_t length = 0;
    uint8_t key = 0, velocity = 0;
  };
  struct Sound {
    double until;
    int part;
    uint8_t key;
  };
  const Play* play_ = nullptr;
  Head heads[MOST_PARTS];
  Sound sounds[MOST];
  int sounding = 0;
  bool running = false;
  uint32_t last = 0;
  double at = 0, per = 1;

  MidiMsg off(const Sound& s) const { return MidiMsg::noteOff(play_->parts[static_cast<size_t>(s.part)].channel, s.key); }
  template <typename Put>
  void letGo(int k, double frame, Put&& put) {
    put(sounds[k].part, off(sounds[k]), frame);
    sounds[k] = sounds[--sounding];
  }
  void advance(int k) {
    Head& h = heads[k];
    const Part& p = play_->parts[static_cast<size_t>(k)];
    if (h.from >= p.notesEnd) {
      if (!play_->loops || !p.count) return void(h.there = false);
      h.lap += play_->length, h.start = h.lap, h.from = p.notes;
    }
    Play::Note n;
    h.there = play_->next(h.from, p.notesEnd, n);
    h.start += n.after, h.length = n.length, h.key = n.key, h.velocity = n.velocity;
  }
  // Every part's next note the first from tick `n` of the clock on
  void seek(uint32_t n) {
    if (!play_) return;
    const double from = static_cast<double>(n) * play_->ticks / CLOCK;
    for (int k = 0; k < static_cast<int>(play_->parts.size()); ++k) {
      Head& h = heads[k];
      h = Head{};
      h.from = play_->parts[static_cast<size_t>(k)].notes;
      if (play_->loops) h.lap = h.start = std::floor(from / play_->length) * play_->length;
      if (!play_->parts[static_cast<size_t>(k)].count) continue;
      do advance(k);
      while (h.there && h.start < from);
    }
  }
};

}  // namespace mc::cells::play
