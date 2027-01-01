#pragma once
// The Cells route's port (mc::brain::ports::E): what the voices send a track on it, each MIDI channel to a part of its
// own, a cells instrument on the engine stage. A channel's program change asks for the instrument its part plays
// (bank 1, the built-in ones from 0, cells/instruments.h); its first note before one asks for program 0. Volume (CC 7)
// and pan (CC 10) set its part's place in the mix; CC 70 to 77 turn its instrument's knobs (mc::brain's track knobs),
// kept until its next program so that the instrument built after them still takes them; everything else a cells engine reads goes to its part, stamped with
// the frame it is due at (engine/port.h). A channel past the last free part is refused, and counted.
// Plan: https://claude.ai/artifact/MqCz6FCcKjcT17EAww9Ztj, step 2. Pure: the native tests include it.
#include <atomic>
#include <cstdint>
#include <new>
#include <microcell/engine/port.h>
#include <microcell/midi.h>

namespace fifth::cells {

// Every cells instrument at one level, the chip's: each is heard once as it is built (lib cells/loudness.h) and set so that
// its probe's RMS is TARGET at a full fader, whoever wrote it. The chip's melodies measure .17 to .29 at a full fader,
// .25 on average; the built-in instruments .02 to .15 as cells plays them (wind the quietest, acidbass the loudest). The stage bends what still goes over (audio.h).
static constexpr float TARGET = 0.25f;
static constexpr int PARTS = 8;     // one for each track: the bench on the Tab5 (2026-12-31) found a part costs nothing silent
static constexpr int NONE = -1;     // no part, no program
static constexpr int KEYS = 16;     // keys at once over all the parts (the Engines' audio check, 2026-12-31: 18 % of core 1 at worst with the face)
static constexpr uint8_t BANK = 1;              // the Cells route's programs, as the manifest's "cells" says
static constexpr uint8_t SLOT_FIRST = 64, PROGRAM_LAST = 127;  // a host's slots (cells/slots.h), past the built-in ones (instruments.h)
static constexpr uint8_t INSTRUMENT_VOICES = 16;  // the cells library's (sound.h holds it to that)
static constexpr int KNOBS = 8;                 // a part's knobs, CC_KNOB on (mc::brain::TRACK_KNOBS)
static constexpr uint8_t CC_KNOB = 70;

// How a part is mixed: its level and pan as the stage takes them (0 to 1, pan .5 the middle)
struct Mix {
  void (*level)(void* ctx, int part, float v) = nullptr;
  void (*pan)(void* ctx, int part, float v) = nullptr;
  void (*knob)(void* ctx, int part, int k, float v) = nullptr;
  void* ctx = nullptr;
};

class Router : public mc::MidiOut {
public:
  // `queues`: each part's events on the stage, `clock` the stage's frames
  Router(mc::engine::Events* const (&queues)[PARTS], const mc::engine::FrameClock& clock, Mix mix = Mix()) : mix_(mix) {
    for (int p = 0; p < PARTS; ++p) ports_[p] = new (portRoom_[p]) mc::engine::Port(*queues[p], clock);
    for (auto& c : partOf_) c.store(NONE, std::memory_order_relaxed);
    for (auto& w : wanted_) w.store(NONE, std::memory_order_relaxed);
    for (auto& p : knob_)
      for (auto& k : p) k.store(NONE, std::memory_order_relaxed);
  }

  void writeRaw(const uint8_t* data, size_t len, bool markActivity = true) override {
    for (size_t i = 0; i < len; ++i) take(data[i]);
    if (markActivity) active_ = true;
  }
  bool isActive(uint32_t, uint32_t) const override { return active_; }

  // ---- from any task
  int partOf(int channel) const { return channel >= 1 && channel <= 16 ? partOf_[channel - 1].load(std::memory_order_relaxed) : NONE; }
  int channelOf(int part) const {
    for (int ch = 1; ch <= 16; ++ch)
      if (partOf(ch) == part) return ch;
    return 0;
  }
  // The program part `part` is to play (the loader's to build), NONE while no channel has it
  int wanted(int part) const { return part >= 0 && part < PARTS ? wanted_[part].load(std::memory_order_acquire) : NONE; }
  // Knob `k` of part `part` as last turned since its program was asked (0 to 127), NONE while it isn't
  int knobAsked(int part, int k) const {
    return part >= 0 && part < PARTS && k >= 0 && k < KNOBS ? knob_[part][k].load(std::memory_order_acquire) : NONE;
  }
  uint32_t refused() const { return refused_.load(std::memory_order_relaxed); }
  uint32_t dropped() const {
    uint32_t n = 0;
    for (const auto* p : ports_) n += p->dropped();
    return n;
  }

private:
  mc::engine::Port* ports_[PARTS] = {};
  alignas(mc::engine::Port) unsigned char portRoom_[PARTS][sizeof(mc::engine::Port)];
  Mix mix_;
  std::atomic<int8_t> partOf_[16];
  std::atomic<int16_t> wanted_[PARTS];
  std::atomic<int16_t> knob_[PARTS][KNOBS];
  std::atomic<uint32_t> refused_{0};
  bool active_ = false;

  mc::MidiMsg msg;
  uint8_t need = 0, have = 0;
  bool inSysEx = false;

  void take(uint8_t b) {
    if (b >= 0xF8) return;  // realtime
    if (b == 0xF0) return void(inSysEx = true);
    if (b == 0xF7) return void(inSysEx = false);
    if (b & 0x80) {
      inSysEx = false;
      msg = mc::MidiMsg{0, b, 0, 0};
      need = b >= 0xF0 ? 0 : static_cast<uint8_t>(msg.byteLength() - 1);
      have = 0;
      return;
    }
    if (inSysEx || need == 0 || have >= need) return;
    (have == 0 ? msg.data1 : msg.data2) = b;
    if (++have == need) apply(msg);
  }

  // The part channel `ch` has, given one if it has none; NONE where none is left
  int claim(int ch) {
    if (const int p = partOf(ch); p != NONE) return p;
    for (int p = 0; p < PARTS; ++p)
      if (!channelOf(p)) return partOf_[ch - 1].store(static_cast<int8_t>(p), std::memory_order_relaxed), p;
    refused_.fetch_add(1, std::memory_order_relaxed);
    return NONE;
  }

  void apply(const mc::MidiMsg& m) {
    const int ch = (m.status & 0x0F) + 1;
    const uint8_t kind = m.status & 0xF0;
    if (kind == 0xC0) {
      if (const int p = claim(ch); p != NONE) {
        for (auto& k : knob_[p]) k.store(NONE, std::memory_order_relaxed);
        wanted_[p].store(m.data1, std::memory_order_release);
      }
      return;
    }
    if (kind == 0xB0 && (m.data1 == 0 || m.data1 == 32)) return;  // (the bank: the Cells route has one)
    int p = partOf(ch);
    if (p == NONE) {
      if (!m.isNoteOn()) return;  // (nothing sounds there to end or bend)
      if ((p = claim(ch)) == NONE) return;
      wanted_[p].store(0, std::memory_order_release);
    }
    if (kind == 0xB0 && m.data1 == 7) {
      if (mix_.level) mix_.level(mix_.ctx, p, static_cast<float>(m.data2) / 127.0f);
      return;
    }
    if (kind == 0xB0 && m.data1 >= CC_KNOB && m.data1 < CC_KNOB + KNOBS) {
      knob_[p][m.data1 - CC_KNOB].store(m.data2, std::memory_order_release);
      if (mix_.knob) mix_.knob(mix_.ctx, p, m.data1 - CC_KNOB, static_cast<float>(m.data2) / 127.0f);
      return;
    }
    if (kind == 0xB0 && m.data1 == 10) {
      if (mix_.pan) mix_.pan(mix_.ctx, p, static_cast<float>(m.data2) / 127.0f);
      return;
    }
    ports_[p]->send(m);
  }
};

}  // namespace fifth::cells
