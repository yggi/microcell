#pragma once
// vox-cell's instrument on the board: the field drawn full screen, the fingers read each loop, the
// engine rendered on core 1, the corner rings drawn over the field while one is open. The pure
// parts are instrument.h, engine.h, grains.h, look.h and rings.h; this is their host: the panel, the
// GT911, I2S, the hand-off of the voices' targets and the births' grains between the cores, scenes
// and settings in Preferences, and MIDI on UART0 (H1's RXD and TXD, the serial console's pins: while
// MIDI is on, the console is off).
#include <Arduino.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>

#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <new>
#include <microcell/in/gt911.h>
#include <microcell/midi.h>
#include <microcell/out/audio_i2s.h>

#include "board_4848.h"
#include "display_4848.h"
#include "engine.h"
#include "icons.h"
#include "instrument.h"
#include "look.h"
#include "rings.h"

namespace voxcell::play {

using Inst = instrument::Instrument<board::W>;

struct Play {
  Inst in;
  look::Palette<Inst> pal;
  uint16_t colour565[instrument::MAX_DEGREES][instrument::BANDS][look::LEVELS];
  uint16_t ground = 0;
  Engine* engine = nullptr;  // on the heap, in internal RAM (its reverb is about 57 KB)
  mc::out::AudioI2s out;
  // the targets, handed from the loop (core 0) to the audio task (core 1)
  portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
  instrument::Target shared[instrument::VOICES];
  volatile bool fresh = false;
  volatile int moodShared = 0;
  instrument::Events eventsShared;  // the grains not yet taken by the audio task
  volatile bool eventsFresh = false;
  // the audio task's time a block, for "load"
  volatile uint32_t loadSumUs = 0, loadWorstUs = 0, loadBlocks = 0;
  enum Doing : uint8_t { IDLE, DRAWING, SAVING };
  volatile uint8_t doing = IDLE, worstDoing = IDLE;  // what the loop does now; did in the worst block
  volatile bool worstPressed = false;
  volatile int voiceNotesWanted = -1;  // a new count for the voice, taken by the audio task
  bool midi = false;  // MIDI on UART0 at 31250 (prefs "midi"); the console at 115200 when off
  volatile uint8_t volumePct = 40;
  instrument::Finger fingers[5];
  int fingerCount = 0;
  rings::Rings<board::W> rings;
  Preferences* prefs = nullptr;
  void (*enterTest)() = nullptr;
  uint8_t light = 100;  // the backlight, percent above BL_FLOOR
  bool soundDirty = false;  // a fader moved: kept in Preferences once the ring closes
  bool voiceDirty = false;  // a macro's ray moved: the same
  living::Macros macros;    // the voice's: yours, and the field's pull on them
  uint32_t fieldSeen = 0;
  float macrosSent[living::MACROS] = {-1, -1, -1, -1, -1};
  Engine::Macros macroShared;
  volatile bool macroFresh = false;
  bool drawnOnce = false;
  bool ringDrawn = false;  // the open ring's overlay is on the screen
  uint8_t under[instrument::CELLS] = {};  // cells an overlay covers (the field doesn't draw them)
  uint8_t drawnSize[instrument::CELLS] = {};  // each cell's square as drawn, pixels (0: none)
  uint16_t drawnColour[instrument::CELLS] = {};
  int faderDrawn[rings::MAX_ITEMS] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
  uint32_t lastLoop = 0;
  // the hint line over the field's top: a gesture's word as it happens, an item's name under the
  // finger in a corner, a demo's word while nothing touches
  char hint[32] = "";
  bool hintShown = false;
  uint32_t hintUntil = 0, idleSince = 0;
  int didSeen = 0, hotSeen = -2;
  uint16_t scaleColour[12] = {};  // the wheel's colour of each semitone over the key
  float wave[instrument::CELLS] = {};  // each cell's lag behind the breath, from the field's middle
  // the rings drawn over the field this frame and the last: fingers, a tap's ripple, a demo's ghosts
  struct Mark {
    int16_t x, y, r;
    uint16_t colour;
    bool operator==(const Mark& o) const { return x == o.x && y == o.y && r == o.r && colour == o.colour; }
  };
  static constexpr int MARKS = 12;
  Mark marks[MARKS], drawn[MARKS];
  int markCount = 0, drawnCount = 0;
  int tapSeen = 0;
  uint32_t tapAt = 0;
  int demo = 0;
  uint32_t demoAt = 0;
  int keyDrawn = 0;  // the key the colours were made for

  bool begin(uint32_t seed) {
    in.begin(seed, 0);  // an empty field: the first touch plants the first seed
    for (int i = 0; i < instrument::CELLS; ++i) {
      const float dx = (i % instrument::COLS) - 11.5f, dy = (i / instrument::COLS) - 11.5f;
      wave[i] = std::sqrt(dx * dx + dy * dy) / 16.0f * 0.3f;  // the edge a third of a breath behind the middle
    }
    if (prefs) {
      volumePct = prefs->getUChar("vol", 25);
      // percent ("bright"); before the faders, five steps ("light", 0 to 4)
      light = prefs->isKey("bright") ? prefs->getUChar("bright", 100) : static_cast<uint8_t>(prefs->getUChar("light", 4) % 5 * 25);
      if (light > 100) light = 100;
      in.setMood(prefs->getUChar("mood", 0));
      in.setScale(prefs->getUChar("scale", 0));
      if (prefs->getBool("midi", false)) setMidi(true);
      in.percussion = prefs->getBool("perc", true);
      uint8_t m[living::MACROS + 1];
      if (prefs->isKey("macros") && prefs->getBytesLength("macros") == sizeof(m) && prefs->getBytes("macros", m, sizeof(m))) {
        for (int i = 0; i < living::MACROS; ++i) macros.set[i] = macros.now[i] = (m[i] > 100 ? 100 : m[i]) / 100.0f;
        macros.life = (m[living::MACROS] > 100 ? 100 : m[living::MACROS]) / 100.0f;
      }
    }
    board::backlight(duty());
    colours();
    // internal RAM, as its comment says: a plain new of its size would land in PSRAM, too slow for the sound
    void* mem = heap_caps_malloc(sizeof(Engine), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    engine = mem ? new (mem) Engine() : new Engine();
    engine->clock = [] { return static_cast<uint64_t>(esp_timer_get_time()); };
    // the pads now; the voice in the sound task, on core 1: its first set-up builds the cells library's wave
    // tables, seconds of work that would starve core 0's watchdog here (setup and loop run on core 0)
    engine->beginPads();
    if (prefs) engine->setVoiceNotes(prefs->getUChar("voice", 4));
    publish();
    if (!out.begin(48000, board::I2S_BCK, board::I2S_WS, board::I2S_DOUT, BLOCK, 8)) return false;
    xTaskCreatePinnedToCore(task, "sound", 16384, this, configMAX_PRIORITIES - 2, nullptr, 1);
    return true;
  }

  // The loop's turn: the latest fingers (n < 0: the chip had nothing new), the field, the screen
  void loop(lgfx::LGFX_Device& d, const mc::in::TouchPoint* pts, int n, uint32_t now) {
    if (n >= 0) {
      fingerCount = n;
      for (int i = 0; i < n; ++i) fingers[i] = {pts[i].id, pts[i].x, pts[i].y, pts[i].size};
    }
    instrument::Finger field[5];
    rings::Pick pick;
    const int k = rings.update(fingers, fingerCount, now, field, pick);
    if (pick.fader >= 0) {
      if (rings.open() == rings::Corner::Voice) voiceFade(pick.fader, pick.value);
      else fade(static_cast<rings::Sound>(pick.fader), pick.value);
    }
    doing = SAVING;
    if (pick.corner != rings::Corner::None && pick.index >= 0) act(pick);
    if (soundDirty && rings.open() == rings::Corner::None) {
      soundDirty = false;
      if (prefs) prefs->putUChar("vol", volumePct), prefs->putUChar("bright", light);
    }
    if (voiceDirty && rings.open() == rings::Corner::None) {
      voiceDirty = false;
      saveMacros();
    }
    doing = IDLE;
    if (midi) midiIn();
    if (in.update(field, k, now)) publish();
    ring(in.takeEvents(), now);
    if (midi) midiDue(now);
    // the cells' glow (their size and light) eased over about half a generation, whatever the frame rate
    const uint32_t dt = lastLoop ? now - lastLoop : 20;
    lastLoop = now;
    // the living macros: the field's last count, followed over a breath, to the voice
    if (in.fieldVersion != fieldSeen) fieldSeen = in.fieldVersion, macros.field(in.field, instrument::CELLS);
    macros.update(static_cast<float>(dt), static_cast<float>(in.generationMs) * Inst::BREATH, in.breath(now));
    publishMacros();
    const uint32_t rate = 256u * dt / (in.generationMs * 45 / 100 + 1);
    in.life.fade(static_cast<uint8_t>(rate < 6 ? 6 : rate > 160 ? 160 : rate));
    hints(now, fingerCount > 0);
    doing = DRAWING;
    draw(d, now);
    doing = IDLE;
  }

  // MIDI on H1 (UART0 at 31250), or the console back (115200)
  void setMidi(bool on) {
    if (on == midi) return;
    if (on) {
      Serial.println("voxcell: MIDI on H1 (RXD in, TXD out); the console is off until the sound ring's \"midi\" again");
      Serial.flush();
      Serial.updateBaudRate(31250);
      parser.reset();
    } else {
      for (auto& d : due)
        if (d.on == 0 && d.at) sendNote(static_cast<uint8_t>(0x80 | d.ch), d.note, 0), d.at = 0;  // what is still sounding, ended
      Serial.flush();
      Serial.updateBaudRate(115200);
      Serial.println("voxcell: MIDI off, the console is back");
    }
    midi = on;
    if (prefs) prefs->putBool("midi", on);
  }

  // The audio task's load since the last call: its mean and worst block, in microseconds of BLOCK_US; the voice's
  // mean share of a block; what the loop was doing when the worst block came, and whether the voice pressed in it
  struct Load {
    uint32_t meanUs, worstUs, voiceUs, percUs;
    const char* worstWhile;
    bool worstPressed;
    int voiceNotes, voiceSounding;
  };
  Load load() {
    const uint32_t n = loadBlocks;
    static const char* const DOING[] = {"idle", "drawing", "saving"};
    Load l{n ? loadSumUs / n : 0, loadWorstUs, n && engine ? engine->voiceUsSum / n : 0, n && engine ? engine->percUsSum / n : 0,
           DOING[worstDoing % 3], worstPressed,
           engine ? engine->notesOfVoice() : 0, engine ? engine->voiceSounding() : 0};
    loadSumUs = 0, loadWorstUs = 0, loadBlocks = 0;
    if (engine) engine->voiceUsSum = 0, engine->percUsSum = 0;
    return l;
  }
  // The scan line's percussion on or off, kept in prefs "perc"
  void setPercussion(bool on) {
    in.percussion = on;
    if (prefs) prefs->putBool("perc", on);
  }
  // The voice's notes (0: the pads alone), kept in prefs "voice"
  void setVoiceNotes(int k) {
    if (!engine) return;
    voiceNotesWanted = k;
    if (prefs) prefs->putUChar("voice", static_cast<uint8_t>(k));
  }
  const char* volatile voiceWhy = nullptr;  // why the voice didn't start (null: it did)
  volatile uint32_t voiceSetupMs = 0;          // how long its set-up took, on core 1
  static constexpr uint32_t BLOCK_US = 1333;

  uint16_t duty() const { return static_cast<uint16_t>(board::BL_FLOOR + (1023 - board::BL_FLOOR) * light / 100); }

private:
  static constexpr size_t BLOCK = 64;  // 1.33 ms at 48 kHz

  // the palette for the field's key, in the panel's 16 bits
  void colours() {
    pal.build(in);
    ground = lgfx::color565(look::GROUND >> 16, (look::GROUND >> 8) & 0xFF, look::GROUND & 0xFF);
    for (int k = 0; k < DOT_LEVELS; ++k) {  // the ground's dots: from the ground toward a cool grey, never far
      const float t = 0.5f * k / (DOT_LEVELS - 1);
      const auto mix = [&](int shift, int to) {
        const int g = (look::GROUND >> shift) & 0xFF;
        return static_cast<uint8_t>(g + (to - g) * t);
      };
      dotColour[k] = lgfx::color565(mix(16, 0x70), mix(8, 0x88), mix(0, 0xA8));
    }
    for (int d = 0; d < instrument::MAX_DEGREES; ++d)
      for (int b = 0; b < instrument::BANDS; ++b)
        for (int k = 0; k < look::LEVELS; ++k) {
          const uint32_t c = pal.colour[d][b][k];
          colour565[d][b][k] = lgfx::color565(c >> 16, (c >> 8) & 0xFF, c & 0xFF);
        }
    for (int k = 0; k < 12; ++k) {
      const uint32_t c = mc::color::note(in.root + 24 + in.key + k);
      scaleColour[k] = lgfx::color565(c >> 16, (c >> 8) & 0xFF, c & 0xFF);
    }
    keyDrawn = in.keyVersion;
  }

  // what a ring's lift picked
  void act(const rings::Pick& p) {
    switch (p.corner) {
      case rings::Corner::Voice:
        if (p.index < rings::VOICE_RAYS) break;  // the rays: set as they moved
        in.setMood(p.index - rings::VOICE_RAYS);
        if (prefs) prefs->putUChar("mood", static_cast<uint8_t>(p.index - rings::VOICE_RAYS));
        break;
      case rings::Corner::Scale:
        in.setScale(p.index);
        if (prefs) prefs->putUChar("scale", static_cast<uint8_t>(p.index));
        break;
      case rings::Corner::Sound:
        switch (static_cast<rings::Sound>(p.index)) {
          case rings::Sound::Test:
            if (enterTest) enterTest();
            break;
          case rings::Sound::Midi: setMidi(!midi); break;
          default: break;  // the faders: set as they moved
        }
        break;
      case rings::Corner::Scenes: {
        char key[8];
        std::snprintf(key, sizeof(key), "scene%d", p.index);
        if (!prefs) break;
        if (p.keep) {
          const instrument::Scene sc = in.snapshot();
          prefs->putBytes(key, &sc, sizeof(sc));
        } else if (prefs->getBytesLength(key) == sizeof(instrument::Scene)) {
          static instrument::Scene sc;
          prefs->getBytes(key, &sc, sizeof(sc));
          in.load(sc);
        }
        break;
      }
      default: break;
    }
    publish();
  }

  // A generation's grains and thump to the audio task; with MIDI on, its births out as notes
  void ring(const instrument::Events& e, uint32_t now) {
    if (e.grains == 0 && e.pulse <= 0 && e.hits == 0) return;
    for (int h = 0; h < e.hits; ++h)  // each struck cell flashes
      if (e.hit[h].cell >= 0) flash[flashNext++ % FLASHES] = {e.hit[h].cell, now};
    portENTER_CRITICAL(&lock);
    if (!eventsFresh) eventsShared = instrument::Events{};
    for (int g = 0; g < e.grains && eventsShared.grains < instrument::MAX_GRAINS; ++g) eventsShared.grain[eventsShared.grains++] = e.grain[g];
    for (int h = 0; h < e.hits && eventsShared.hits < instrument::MAX_HITS; ++h) eventsShared.hit[eventsShared.hits++] = e.hit[h];
    if (e.pulse > 0) eventsShared.pulse = e.pulse, eventsShared.pulsePitch = e.pulsePitch;
    eventsFresh = true;
    portEXIT_CRITICAL(&lock);
    if (!midi) return;
    for (int g = 0; g < e.grains; ++g) {
      const auto& gr = e.grain[g];
      const int note = static_cast<int>(gr.pitch + 0.5f);
      const int vel = 20 + static_cast<int>(100.0f * (gr.level > 1 ? 1 : gr.level));
      schedule(now + gr.delayMs, note, vel);
      schedule(now + gr.delayMs + NOTE_MS, note, 0);
    }
    for (int h = 0; h < e.hits; ++h) {  // the percussion on channel 2
      const int note = static_cast<int>(e.hit[h].pitch + 0.5f);
      const int vel = 20 + static_cast<int>(100.0f * (e.hit[h].level > 1 ? 1 : e.hit[h].level));
      schedule(now, note, vel, 1);
      schedule(now + NOTE_MS / 2, note, 0, 1);
    }
  }

  // MIDI in: note on plants a seed, CC 1 sets the rate (any channel)
  void midiIn() {
    mc::MidiMsg m;
    while (Serial.available() > 0)
      if (parser.feed(static_cast<uint8_t>(Serial.read()), m)) {
        if (m.isNoteOn()) in.noteIn(m.data1, m.data2), publish();
        else if (m.isCc() && m.data1 == 1) in.rateIn(m.data2);
      }
  }

  // births out as notes on channel 1, NOTE_MS long, each when its grain rings
  static constexpr uint32_t NOTE_MS = 180;
  static constexpr int DUE = 2 * 2 * instrument::MAX_GRAINS + 4 * instrument::MAX_HITS;  // two generations' ons and offs, the strikes'
  struct Due {
    uint32_t at;  // 0: free
    uint8_t note, on;  // on: velocity, 0 an off
    uint8_t ch;        // its channel, 0 to 15
  };
  Due due[DUE] = {};
  mc::MidiStreamParser parser;

  void schedule(uint32_t at, int note, int vel, uint8_t ch = 0) {
    if (!at) at = 1;
    for (auto& d : due)
      if (!d.at) {
        d = {at, static_cast<uint8_t>(note & 0x7F), static_cast<uint8_t>(vel & 0x7F), static_cast<uint8_t>(ch & 0x0F)};
        return;
      }
    // full: the note is dropped, but never its off (an off takes the oldest on's place)
    if (vel) return;
    for (auto& d : due)
      if (d.on) {
        d = {at, static_cast<uint8_t>(note & 0x7F), 0, static_cast<uint8_t>(ch & 0x0F)};
        return;
      }
  }
  void midiDue(uint32_t now) {
    for (auto& d : due)
      if (d.at && static_cast<int32_t>(now - d.at) >= 0) {
        sendNote(static_cast<uint8_t>((d.on ? 0x90 : 0x80) | d.ch), d.note, d.on);
        d.at = 0;
      }
  }
  static void sendNote(uint8_t status, uint8_t note, uint8_t vel) {
    const uint8_t b[3] = {status, note, vel};
    Serial.write(b, 3);
  }

  void publish() {
    portENTER_CRITICAL(&lock);
    for (int v = 0; v < instrument::VOICES; ++v) shared[v] = in.voices()[v];
    moodShared = in.moodIndex;
    fresh = true;
    portEXIT_CRITICAL(&lock);
  }

  // The macros, kept in prefs "macros" (six percents: the five, then life)
  void saveMacros() {
    if (!prefs) return;
    uint8_t m[living::MACROS + 1];
    for (int i = 0; i < living::MACROS; ++i) m[i] = static_cast<uint8_t>(macros.set[i] * 100.0f + 0.5f);
    m[living::MACROS] = static_cast<uint8_t>(macros.life * 100.0f + 0.5f);
    prefs->putBytes("macros", m, sizeof(m));
  }
  // What the macros play now, to the audio task where it moved
  void publishMacros() {
    bool moved = false;
    for (int i = 0; i < living::MACROS; ++i) moved |= std::fabs(macros.now[i] - macrosSent[i]) >= 0.004f;
    if (!moved) return;
    for (int i = 0; i < living::MACROS; ++i) macrosSent[i] = macros.now[i];
    Engine::Macros m;
    m.bloom = macros.now[0], m.air = macros.now[1], m.glow = macros.now[2], m.weight = macros.now[3], m.grit = macros.now[4];
    portENTER_CRITICAL(&lock);
    macroShared = m;
    macroFresh = true;
    portEXIT_CRITICAL(&lock);
  }
  // A voice ray moved: a macro's setting, or life
  void voiceFade(int ray, float v) {
    if (ray < living::MACROS) macros.set[ray] = v;
    else if (ray == static_cast<int>(rings::Macro::Life)) macros.life = v;
    voiceDirty = true;
  }

  // A fader's value set: the volume, the light or the speed, at once
  void fade(rings::Sound f, float v) {
    const uint8_t pct = static_cast<uint8_t>(v * 100.0f + 0.5f);
    if (f == rings::Sound::Volume && pct != volumePct) volumePct = pct, soundDirty = true;
    if (f == rings::Sound::Light && pct != light) light = pct, soundDirty = true, board::backlight(duty());
    if (f == rings::Sound::Speed) in.setRate(v);
  }

  // The hint line: a gesture's word as it happens (SAID_MS); in an open corner, the name of the item
  // under the finger; while nothing touches for IDLE_MS (and at the start), a ghost hand shows the
  // gestures one by one, each with its word
  static constexpr uint32_t IDLE_MS = 12000, SAID_MS = 1600, DEMO_MS = 2600, DEMO_GAP_MS = 1000;
  void say(const char* text, uint32_t until) {
    if (!hintShown || std::strcmp(text, hint)) std::snprintf(hint, sizeof(hint), "%s", text), hintChanged = true;
    hintShown = true, hintUntil = until;
  }
  void hints(uint32_t now, bool touching) {
    if (touching) idleSince = now;  // 0 until the first touch: the start is idle
    if (rings.open() != rings::Corner::None) {
      const int h = rings.hotItem();
      if (h != hotSeen) {
        hotSeen = h;
        if (h >= 0) say(rings.items()[h].label, now + 60000);
        else if (hintShown) hintShown = false, hintChanged = true;
      }
      return;
    }
    if (hotSeen != -2) hotSeen = -2, hintShown = false, hintChanged = true;
    if (in.didVersion != didSeen) {
      didSeen = in.didVersion;
      char word[24] = "";
      static const char* const NAMES[12] = {"D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B", "C", "C#"};
      switch (in.did) {
        case instrument::Did::Glider: std::snprintf(word, sizeof(word), "glider"); break;
        case instrument::Did::Brush: std::snprintf(word, sizeof(word), "brush"); break;
        case instrument::Did::Rate: std::snprintf(word, sizeof(word), "%.1f s", in.generationMs / 1000.0f); break;
        case instrument::Did::Key: std::snprintf(word, sizeof(word), "%s", NAMES[in.key % 12]); break;
        case instrument::Did::Exhale: std::snprintf(word, sizeof(word), "exhale"); break;
        case instrument::Did::Freeze: std::snprintf(word, sizeof(word), "frozen"); break;
        case instrument::Did::Thaw: std::snprintf(word, sizeof(word), "alive"); break;
        default: break;
      }
      if (word[0]) say(word, now + SAID_MS);
    }
    const bool idle = !touching && (!idleSince || now - idleSince >= IDLE_MS);
    if (idle && static_cast<int32_t>(now - demoAt) >= static_cast<int32_t>(DEMO_MS + DEMO_GAP_MS)) {
      demoAt = now, demo = (demo + 1) % DEMO_COUNT;
      say(DEMOS[demo].word, now + DEMO_MS);
    }
    if (!idle) demoAt = now - DEMO_MS;  // a touch ends a demo; the next starts once idle again
    if (hintShown && static_cast<int32_t>(now - hintUntil) >= 0) hintShown = false, hintChanged = true;
  }
  bool hintChanged = false;
  static constexpr int HINT_C0 = 4, HINT_C1 = 19, HINT_R1 = 1;  // the hint's plate: cells 4-19 of rows 0-1
  static bool inHint(int i) { return i / instrument::COLS <= HINT_R1 && i % instrument::COLS >= HINT_C0 && i % instrument::COLS <= HINT_C1; }

  // A demo: a ghost hand of n fingers moving from one place to another (two or more on a line `span`
  // apart, turned `turn` degrees), each finger a ring; `taps` quick touches instead of a held one
  struct Demo {
    const char* word;
    uint8_t n, taps;
    int16_t x0, y0, x1, y1, span0, span1, turn0, turn1;
  };
  static constexpr Demo DEMOS[] = {
      {"tap", 1, 1, 240, 260, 240, 260, 0, 0, 0, 0},
      {"drag", 1, 0, 120, 300, 360, 220, 0, 0, 0, 0},
      {"hold", 1, 0, 240, 300, 240, 300, 0, 0, 0, 0},
      {"double tap", 1, 2, 300, 200, 300, 200, 0, 0, 0, 0},
      {"spread", 2, 0, 240, 260, 240, 260, 80, 220, 0, 0},
      {"turn", 2, 0, 240, 260, 240, 260, 160, 160, 0, 60},
      {"swipe", 3, 0, 240, 160, 240, 360, 160, 160, 0, 0},
      {"palm", 5, 0, 240, 260, 240, 260, 240, 240, 0, 0},
      {"corner", 1, 0, 36, 444, 36, 444, 0, 0, 0, 0},
  };
  static constexpr int DEMO_COUNT = sizeof(DEMOS) / sizeof(DEMOS[0]);

  // This frame's rings: the fingers (in their colour, larger as they press), a tap's ripple, a demo
  void markUp(uint32_t now) {
    markCount = 0;
    if (rings.open() != rings::Corner::None) return;
    static constexpr uint16_t GHOST = 0x8C71, WHITE = 0xFFFF;
    instrument::Contact c[5];
    const int n = in.contacts(c);
    for (int i = 0; i < n && markCount < MARKS; ++i) {
      const int band = Inst::bandOf(std::min(instrument::ROWS - 1, std::max(0, c[i].y / Inst::CELL)));
      const uint16_t col = c[i].gesture ? WHITE : colour565[c[i].colour % instrument::MAX_DEGREES][band][15];
      const int r = 22 + (c[i].holding ? static_cast<int>(12 * c[i].pressure) : 0);
      marks[markCount++] = {c[i].x, c[i].y, static_cast<int16_t>(r), col};
    }
    if (in.tapVersion != tapSeen) tapSeen = in.tapVersion, tapAt = now;
    if (tapAt && now - tapAt < 360 && markCount < MARKS) {  // a ripple, widening and fading
      const int k = static_cast<int>(now - tapAt);
      const int band = Inst::bandOf(std::min(instrument::ROWS - 1, std::max(0, in.tapY / Inst::CELL)));
      marks[markCount++] = {static_cast<int16_t>(in.tapX), static_cast<int16_t>(in.tapY), static_cast<int16_t>(12 + k / 8),
                            colour565[in.tapColour % instrument::MAX_DEGREES][band][15 - k / 30]};
    }
    for (const Flash& f : flash)  // a struck cell: a white ring, widening and fading
      if (f.at && now - f.at < FLASH_MS && markCount < MARKS) {
        const int k = static_cast<int>(now - f.at), C = Inst::CELL;
        const uint8_t v = static_cast<uint8_t>(255 - 200 * k / FLASH_MS);
        marks[markCount++] = {static_cast<int16_t>((f.cell % instrument::COLS) * C + C / 2), static_cast<int16_t>((f.cell / instrument::COLS) * C + C / 2),
                              static_cast<int16_t>(10 + k / 24), lgfx::color565(v, v, v)};
      }
    if (n || !demoAt) return;
    const uint32_t t = now - demoAt;
    if (t >= DEMO_MS) return;
    const Demo& dm = DEMOS[demo];
    const float k = static_cast<float>(t) / DEMO_MS;
    if (dm.taps) {  // quick touches: 0.2 s each, 0.15 s apart, from 0.2 s in
      for (int i = 0; i < dm.taps; ++i) {
        const int from = 200 + i * 350;
        if (t >= static_cast<uint32_t>(from) && t < static_cast<uint32_t>(from + 200)) marks[markCount++] = {dm.x0, dm.y0, 22, GHOST};
        if (t >= static_cast<uint32_t>(from + 200) && t < static_cast<uint32_t>(from + 560))
          marks[markCount++] = {dm.x0, dm.y0, static_cast<int16_t>(14 + (t - from - 200) / 8), GHOST};
      }
      return;
    }
    const float x = dm.x0 + (dm.x1 - dm.x0) * k, y = dm.y0 + (dm.y1 - dm.y0) * k;
    const float span = dm.span0 + (dm.span1 - dm.span0) * k, turn = (dm.turn0 + (dm.turn1 - dm.turn0) * k) / 57.2957795f;
    const bool hold = dm.n == 1 && dm.x0 == dm.x1 && dm.y0 == dm.y1;
    for (int i = 0; i < dm.n && markCount < MARKS; ++i) {
      float px = x, py = y;
      if (dm.n == 5) {  // a palm: five round the middle
        const float a = (i * 50 - 190) / 57.2957795f;
        px += span / 2 * std::cos(a), py += span / 2 * std::sin(a) * 0.8f;
      } else if (dm.n > 1) {
        const float along = span * (static_cast<float>(i) / (dm.n - 1) - 0.5f);
        px += along * std::cos(turn), py += along * std::sin(turn);
      }
      marks[markCount++] = {static_cast<int16_t>(px), static_cast<int16_t>(py), static_cast<int16_t>(hold ? 22 + 12 * k : 22), GHOST};
    }
  }

  // The ground between the cells: a faint dot in each empty cell, its light drifting in a slow wave
  // across the field (DRIFT_MS a lap), lit where the scan line passes and a little behind it; a struck
  // cell's flash a ring, widening and fading (FLASH_MS). Drawn where a dot's light changed.
  static constexpr uint32_t DRIFT_MS = 24000, FLASH_MS = 240;
  static constexpr int DOT_LEVELS = 8;
  void drawGround(lgfx::LGFX_Device& d, uint32_t now, bool dim) {
    const int C = Inst::CELL, line = in.scanColumn();
    const bool scanning = perc::KITS[in.moodIndex % 5].level > 0 && in.percussion && !dim;
    const float drift = static_cast<float>(now % DRIFT_MS) / DRIFT_MS;
    for (int i = 0; i < instrument::CELLS; ++i) {
      if (drawnSize[i] || under[i] || (hintShown && inHint(i))) continue;
      const int c = i % instrument::COLS, r = i / instrument::COLS;
      const float w = 0.5f + 0.5f * std::sin(6.2831853f * (drift - static_cast<float>(c + r) / (2 * instrument::COLS)));
      int level = 1 + static_cast<int>(w * 1.99f);  // 1 or 2: barely there
      if (scanning && line >= 0) {
        const int behind = (line - c + instrument::COLS) % instrument::COLS;
        if (behind < 3) level += 3 - behind;
      }
      if (dim) level = 1;
      if (level == dotDrawn[i]) continue;
      dotDrawn[i] = static_cast<uint8_t>(level);
      d.fillRect(c * C + C / 2 - 1, r * C + C / 2 - 1, 2, 2, dotColour[level]);
    }
  }
  uint8_t dotDrawn[instrument::CELLS] = {};  // the light its dot was drawn in (0: none)
  uint16_t dotColour[DOT_LEVELS] = {};
  struct Flash {
    int16_t cell;
    uint32_t at;
  };
  static constexpr int FLASHES = 8;
  Flash flash[FLASHES] = {};
  uint32_t flashNext = 0;

  // One cell: a square as large as its glow, breathing with the breath (a slow swell, a quick lift
  // at its start, the edge of the field a little behind its middle), drawn by what changed (a shrink
  // by the frame it leaves, so nothing flashes)
  void cell(lgfx::LGFX_Device& d, int i, bool dim, float breath) {
    const int C = Inst::CELL, x = (i % instrument::COLS) * C, y = (i / instrument::COLS) * C;
    const int g = in.life.glow[i];
    float q = breath - wave[i];
    q -= std::floor(q);
    const float swell = 0.5f - 0.5f * std::cos(6.2831853f * q), lift = std::exp(-q * 10.0f);
    const float grow = 0.86f + 0.1f * swell + 0.06f * lift;
    int size = g ? static_cast<int>((2.0f + (C - 2) * g / 255.0f) * grow + 0.5f) : 0;
    size = std::min(C - 2, size) & ~1;  // even: centred on the cell
    int k = (g * (in.age[i] >= 8 ? 13 : 16)) >> 8;
    k = 6 + (k > 15 ? 15 : k) * 9 / 15 + static_cast<int>(2.0f * lift + swell);  // light with the glow and the breath
    if (dim) k >>= 1;
    const uint16_t col = colour565[in.life.hue[i] % instrument::MAX_DEGREES][Inst::bandOf(i / instrument::COLS)][k > 15 ? 15 : k];
    const int was = drawnSize[i];
    if (size == was && (size == 0 || col == drawnColour[i])) return;
    if (size < was) {  // the frame between the old square and the new one, back to the ground
      const int o = (C - was) / 2, n = (C - size) / 2;
      d.fillRect(x + o, y + o, was, n - o, ground);
      d.fillRect(x + o, y + C - n, was, n - o, ground);
      d.fillRect(x + o, y + n, n - o, size, ground);
      d.fillRect(x + C - n, y + n, n - o, size, ground);
    }
    if (size > 0) d.fillRect(x + (C - size) / 2, y + (C - size) / 2, size, size, col);
    if (size != was) dotDrawn[i] = 0;  // its square moved: the ground's dot is gone, or covered
    drawnSize[i] = static_cast<uint8_t>(size), drawnColour[i] = col;
  }

  // the cells under (x0, y0)-(x1, y1) given back to the ground whole, to be drawn again
  void clear(lgfx::LGFX_Device& d, int x0, int y0, int x1, int y1) {
    const int C = Inst::CELL;
    const int c0 = std::max(0, x0 / C), c1 = std::min(instrument::COLS - 1, x1 / C);
    const int r0 = std::max(0, y0 / C), r1 = std::min(instrument::ROWS - 1, y1 / C);
    for (int r = r0; r <= r1; ++r)
      for (int c = c0; c <= c1; ++c) {
        const int i = r * instrument::COLS + c;
        if (under[i] || (hintShown && inHint(i))) continue;
        d.fillRect(c * C, r * C, C, C, ground);
        drawnSize[i] = 0, dotDrawn[i] = 0;
      }
  }

  // The field, and an open ring's items over it: the field lives on beneath, dimmed, the cells under
  // an item (or the hint) left to its plate. Only what changed is drawn (the panel shows each write).
  void draw(lgfx::LGFX_Device& d, uint32_t now) {
    const bool open = rings.open() != rings::Corner::None;
    const bool ringChanged = rings.takeChanged();
    bool all = in.keyVersion != keyDrawn || !drawnOnce;
    if (in.keyVersion != keyDrawn) colours();
    d.startWrite();
    if (!drawnOnce) {
      d.fillScreen(ground), drawnOnce = true;
      std::memset(drawnSize, 0, sizeof(drawnSize));
      std::memset(dotDrawn, 0, sizeof(dotDrawn));
    }
    const int C = Inst::CELL;
    if (open != ringDrawn) {  // opened or closed: its plates given back to the ground, the field again, dimmed or whole
      for (int i = 0; i < instrument::CELLS; ++i)
        if (under[i]) d.fillRect((i % instrument::COLS) * C, (i / instrument::COLS) * C, C, C, ground), drawnSize[i] = 0, dotDrawn[i] = 0;
      std::memset(under, 0, sizeof(under));
      if (open) cover();
      ringDrawn = open, all = true;
      for (auto& f : faderDrawn) f = -1;
    }
    if (hintChanged) {  // the hint's plate cleared; the field takes it back if it is gone
      hintChanged = false;
      d.fillRect(HINT_C0 * C, 0, (HINT_C1 - HINT_C0 + 1) * C, (HINT_R1 + 1) * C, ground);
      for (int i = 0; i < instrument::CELLS; ++i)
        if (inHint(i)) drawnSize[i] = 0, dotDrawn[i] = 0;
      if (hintShown) {
        d.setFont(&fonts::Roboto_Thin_24);
        d.setTextDatum(lgfx::middle_center);
        d.setTextColor(0xE71C, ground);
        d.drawString(hint, board::W / 2, (HINT_R1 + 1) * C / 2);
      }
    }
    // last frame's rings that moved: their cells cleared, to be drawn again under this frame's
    markUp(now);
    for (int j = 0; j < drawnCount; ++j) {
      bool kept = false;
      for (int m = 0; m < markCount && !kept; ++m) kept = drawn[j] == marks[m];
      if (!kept) clear(d, drawn[j].x - drawn[j].r - 2, drawn[j].y - drawn[j].r - 2, drawn[j].x + drawn[j].r + 2, drawn[j].y + drawn[j].r + 2);
    }
    if (!out.running()) {  // say why it is silent where it can be seen
      static bool said = false;
      if (!said || all) {
        said = true;
        d.setFont(&fonts::Font2);
        d.setTextDatum(lgfx::bottom_center);
        d.setTextColor(TFT_WHITE, ground);
        char why[96];
        std::snprintf(why, sizeof(why), "no sound: %s", out.error());
        d.drawString(why, board::W / 2, board::H - 2);
      } else if (voiceWhy) {
        char why[96];
        std::snprintf(why, sizeof(why), "no voice: %s", voiceWhy);
        d.drawString(why, board::W / 2, board::H - 2);
      }
    }
    const float breath = in.breath(now);
    for (int i = 0; i < instrument::CELLS; ++i) {
      if (under[i] || (hintShown && inHint(i))) continue;
      if (all) drawnSize[i] = drawnSize[i] ? C : 0;  // drawn whole again
      if (in.life.glow[i] || drawnSize[i]) cell(d, i, open, breath);
    }
    drawGround(d, now, open);
    // this frame's rings over the cells: two pixels wide
    for (int m = 0; m < markCount; ++m) {
      d.drawCircle(marks[m].x, marks[m].y, marks[m].r, marks[m].colour);
      d.drawCircle(marks[m].x, marks[m].y, marks[m].r - 1, marks[m].colour);
      drawn[m] = marks[m];
    }
    drawnCount = markCount;
    if (open) {
      if (all || ringChanged) drawItems(d);
      else drawFaders(d, false);
      // the keeping arc grows on a rested scene slot
      const int h = rings.hotItem();
      if (h >= 0 && rings.open() == rings::Corner::Scenes && rings.keeping() > 0) {
        const rings::Item& it = rings.items()[h];
        d.fillArc(it.x, it.y, 54, 50, -90, -90 + static_cast<int>(360 * rings.keeping()), TFT_WHITE);
      }
    }
    d.endWrite();
  }

  // A fader's ray: the segment's ends
  static void rayEnds(const rings::Item& it, float from, float to, int& x0, int& y0, int& x1, int& y1) {
    const float a = it.a / 57.2957795f, ux = std::cos(a), uy = -std::sin(a);
    x0 = it.x + static_cast<int>(from * ux), y0 = it.y + static_cast<int>(from * uy);
    x1 = it.x + static_cast<int>(to * ux), y1 = it.y + static_cast<int>(to * uy);
  }
  static constexpr int ICON_OUT = 34;  // a ray's icon, this far beyond its tip
  // An item's plate: the whole cells it may draw on, the field kept off them
  bool onPlate(const rings::Item& it, int i) const {
    const int C = Inst::CELL, cx = (i % instrument::COLS) * C, cy = (i / instrument::COLS) * C;
    if (!it.fader()) {
      const int m = it.r + 22, x0 = (it.x - m) / C, x1 = (it.x + m) / C, y0 = (it.y - m) / C, y1 = (it.y + m) / C;
      return cx / C >= x0 && cx / C <= x1 && cy / C >= y0 && cy / C <= y1;
    }
    // a ray (and its icon beyond): any corner or the middle of the cell within reach of it
    static constexpr int PTS[5][2] = {{0, 0}, {20, 0}, {0, 20}, {20, 20}, {10, 10}};
    for (const auto& p : PTS) {
      float along, across;
      rings::Rings<board::W>::onRay(it, cx + p[0], cy + p[1], along, across);
      const float reach = it.w / 2 + 8.0f;
      if (along > it.from - reach && along < it.h + reach && std::fabs(across) <= reach) return true;
      if (std::fabs(along - (it.h + ICON_OUT)) <= 28 && std::fabs(across) <= 28) return true;
    }
    return false;
  }
  void cover() {
    for (int i = 0; i < instrument::CELLS; ++i)
      for (int k = 0; k < rings.count() && !under[i]; ++k)
        if (onPlate(rings.items()[k], i)) under[i] = 1;
  }

  // An item's icon: the corner's own for its index
  void icon(lgfx::LGFX_Device& d, rings::Corner c, int i, int x, int y, int r, uint16_t col) {
    switch (c) {
      case rings::Corner::Voice:
        switch (static_cast<rings::Macro>(i)) {
          case rings::Macro::Bloom: return icons::bloom(d, x, y, r, col);
          case rings::Macro::Air: return icons::air(d, x, y, r, col);
          case rings::Macro::Glow: return icons::glow(d, x, y, r, col);
          case rings::Macro::Weight: return icons::weight(d, x, y, r, col);
          case rings::Macro::Grit: return icons::grit(d, x, y, r, col);
          case rings::Macro::Life: return icons::life(d, x, y, r, col);
        }
        switch (i - rings::VOICE_RAYS) {
          case 0: icons::garden(d, x, y, r, col, scaleColour[0]); break;
          case 1: icons::tide(d, x, y, r, col); break;
          case 2: icons::moss(d, x, y, r, col); break;
          case 3: icons::rain(d, x, y, r, col); break;
          default: icons::coral(d, x, y, r, col); break;
        }
        break;
      case rings::Corner::Scale: {
        const instrument::Scale& sc = instrument::SCALES[i];
        icons::scale(d, x, y, r, sc.steps, sc.count, scaleColour, 0x4208);
        break;
      }
      case rings::Corner::Sound:
        switch (static_cast<rings::Sound>(i)) {
          case rings::Sound::Volume: icons::volume(d, x, y, r, col); break;
          case rings::Sound::Light: icons::light(d, x, y, r, col); break;
          case rings::Sound::Speed: icons::speed(d, x, y, r, col); break;
          case rings::Sound::Test: icons::test(d, x, y, r, col); break;
          case rings::Sound::Midi: icons::midi(d, x, y, r, col); break;
        }
        break;
      default: break;
    }
  }

  // A kept scene's cells, small, in a disc
  void thumbnail(lgfx::LGFX_Device& d, const instrument::Scene& sc, int x, int y) {
    const int x0 = x - instrument::COLS, y0 = y - instrument::ROWS;
    for (int i = 0; i < instrument::CELLS; ++i)
      if (sc.cells[i]) {
        const int deg = (sc.cells[i] - 1) % instrument::MAX_DEGREES;
        d.fillRect(x0 + 2 * (i % instrument::COLS), y0 + 2 * (i / instrument::COLS), 2, 2,
                   colour565[deg][Inst::bandOf(i / instrument::COLS)][13]);
      }
  }

  void drawItems(lgfx::LGFX_Device& d) {
    const int C = Inst::CELL;
    const rings::Item* it = rings.items();
    const rings::Corner c = rings.open();
    int current = -1;
    if (c == rings::Corner::Voice) current = in.moodIndex + rings::VOICE_RAYS;
    if (c == rings::Corner::Scale) current = in.scaleIndex;
    if (c == rings::Corner::Sound && midi) current = static_cast<int>(rings::Sound::Midi);
    for (int i = 0; i < instrument::CELLS; ++i)
      if (under[i]) d.fillRect((i % instrument::COLS) * C, (i / instrument::COLS) * C, C, C, ground), drawnSize[i] = 0;
    for (int i = 0; i < rings.count(); ++i) {
      if (it[i].fader()) continue;
      const bool hot = i == rings.hotItem();
      const int r = hot ? it[i].r + 8 : it[i].r;
      const uint16_t col = colour565[i % in.scale.count][2][hot ? 13 : 8];
      if (c == rings::Corner::Scenes) {
        static instrument::Scene sc;
        char key[8];
        std::snprintf(key, sizeof(key), "scene%d", i);
        const bool kept = prefs && prefs->getBytesLength(key) == sizeof(instrument::Scene) && prefs->getBytes(key, &sc, sizeof(sc));
        d.fillCircle(it[i].x, it[i].y, r, kept ? 0x18E3 : ground);
        d.drawCircle(it[i].x, it[i].y, r, col), d.drawCircle(it[i].x, it[i].y, r - 1, col);
        if (kept) thumbnail(d, sc, it[i].x, it[i].y);
        else d.drawWideLine(it[i].x - 8, it[i].y, it[i].x + 8, it[i].y, 1.5f, col), d.drawWideLine(it[i].x, it[i].y - 8, it[i].x, it[i].y + 8, 1.5f, col);
        continue;
      }
      d.fillCircle(it[i].x, it[i].y, r, c == rings::Corner::Scale ? 0x18E3 : col);
      if (i == current) d.drawCircle(it[i].x, it[i].y, r + 4, TFT_WHITE), d.drawCircle(it[i].x, it[i].y, r + 5, TFT_WHITE);
      icon(d, c, i, it[i].x, it[i].y, r, TFT_WHITE);
    }
    drawFaders(d, true);
  }

  // The open ring's rays: dark their whole length, bright from their foot to their value, an icon beyond
  // each tip; on the voice's, a white tick where your setting is (the bright part is what plays, the
  // field's pull included); drawn where it moved
  void drawFaders(lgfx::LGFX_Device& d, bool force) {
    const rings::Corner c = rings.open();
    int values[rings::VOICE_RAYS], ticks[rings::VOICE_RAYS], n = 0;
    if (c == rings::Corner::Sound) {
      n = rings::FADERS;
      values[0] = volumePct, values[1] = light, values[2] = static_cast<int>(in.rate() * 100.0f + 0.5f);
      for (int f = 0; f < n; ++f) ticks[f] = -1;
    } else if (c == rings::Corner::Voice) {
      n = rings::VOICE_RAYS;
      for (int f = 0; f < living::MACROS; ++f)
        values[f] = static_cast<int>(macros.now[f] * 100.0f + 0.5f), ticks[f] = static_cast<int>(macros.set[f] * 100.0f + 0.5f);
      values[living::MACROS] = static_cast<int>(macros.life * 100.0f + 0.5f), ticks[living::MACROS] = -1;
    }
    for (int f = 0; f < n; ++f) {
      const int key = values[f] * 101 + ticks[f] + 1;
      if (!force && faderDrawn[f] == key) continue;
      faderDrawn[f] = key;
      const rings::Item& it = rings.items()[f];
      const bool hot = rings.hotItem() == f;
      const int hue = c == rings::Corner::Voice ? f : f * 2;
      const uint16_t col = colour565[hue % in.scale.count][2][hot ? 15 : 12];
      const uint16_t dark = colour565[hue % in.scale.count][2][3];
      const float r = it.w / 2.0f, from = it.from, to = it.h;
      const float split = from + (to - from) * values[f] / 100.0f;
      int x0, y0, x1, y1;
      rayEnds(it, from, to, x0, y0, x1, y1);
      d.drawWideLine(x0, y0, x1, y1, r, dark);
      if (values[f] > 0) {
        rayEnds(it, from, split, x0, y0, x1, y1);
        d.drawWideLine(x0, y0, x1, y1, r, col);
      }
      if (ticks[f] >= 0) {  // your setting: a short white bar across the ray
        const float at = from + (to - from) * ticks[f] / 100.0f, a = it.a / 57.2957795f;
        const float px = std::sin(a) * (r + 3), py = std::cos(a) * (r + 3);  // across the ray, on screen
        int tx, ty, u0, u1;
        rayEnds(it, at, at, tx, ty, u0, u1);
        d.drawWideLine(static_cast<int>(tx - px), static_cast<int>(ty - py), static_cast<int>(tx + px), static_cast<int>(ty + py), 1.5f, TFT_WHITE);
      }
      if (force) {
        int ix, iy, unused0, unused1;
        rayEnds(it, to + ICON_OUT, to + ICON_OUT, ix, iy, unused0, unused1);
        d.fillCircle(ix, iy, 22, ground);
        icon(d, c, f, ix, iy, 40, hot ? TFT_WHITE : 0xB596);
      }
    }
  }

  static void task(void* arg) {
    auto& p = *static_cast<Play*>(arg);
    {
      const char* why = nullptr;
      const int64_t t0 = esp_timer_get_time();
      if (!p.engine->beginVoice(&why)) p.voiceWhy = why ? why : "the voice didn't start";
      p.voiceSetupMs = static_cast<uint32_t>((esp_timer_get_time() - t0) / 1000);
    }
    static float mix[BLOCK * 2];
    static int16_t pcm[BLOCK * 2];
    instrument::Target t[instrument::VOICES];
    instrument::Events e;
    int mood = -1;
    for (;;) {
      if (p.eventsFresh) {
        portENTER_CRITICAL(&p.lock);
        e = p.eventsShared;
        p.eventsFresh = false;
        portEXIT_CRITICAL(&p.lock);
        p.engine->ring(e);
      }
      if (p.fresh) {
        portENTER_CRITICAL(&p.lock);
        for (int v = 0; v < instrument::VOICES; ++v) t[v] = p.shared[v];
        const int m = p.moodShared;
        p.fresh = false;
        portEXIT_CRITICAL(&p.lock);
        p.engine->set(t);
        if (m != mood) p.engine->mood(instrument::MOODS[m]), mood = m;
      }
      if (p.macroFresh) {
        portENTER_CRITICAL(&p.lock);
        const Engine::Macros m = p.macroShared;
        p.macroFresh = false;
        portEXIT_CRITICAL(&p.lock);
        p.engine->macros(m);
      }
      if (p.voiceNotesWanted >= 0) p.engine->setVoiceNotes(p.voiceNotesWanted), p.voiceNotesWanted = -1;
      const uint32_t presses = p.engine->presses;
      const int64_t t0 = esp_timer_get_time();
      p.engine->render(mix, BLOCK);
      bench::toPcm(mix, pcm, BLOCK, p.volumePct / 100.0f);
      const uint32_t us = static_cast<uint32_t>(esp_timer_get_time() - t0);
      p.loadSumUs = p.loadSumUs + us, p.loadBlocks = p.loadBlocks + 1;
      if (us > p.loadWorstUs) p.loadWorstUs = us, p.worstDoing = p.doing, p.worstPressed = p.engine->presses != presses;
      p.out.write(pcm, BLOCK);
    }
  }
};

}  // namespace voxcell::play
