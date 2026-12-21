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
#include <microcell/rt/governor.h>
#include <microcell/rt/memory.h>
#include <microcell/rt/meter.h>
#include <microcell/rt/parts.h>
#include <microcell/rt/place.h>
#include <cctype>
#include <microcell/screen/compositor.h>
#include <microcell/screen/dream.h>
#include <microcell/screen/elements.h>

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
  // The realtime backbone (lib microcell/rt): the sound task's time a block, section by section (the engine's parts,
  // then the time it waits on I2S), against its 1333 us; the loop's (touch, the field, drawing) a turn; the
  // governor that sheds the sound's load before it breaks up (its steps in begin()); the optional parts by name
  // (main.cpp adds them, the console switches them). The governor's acts run on the sound task.
  static uint64_t now() { return static_cast<uint64_t>(esp_timer_get_time()); }
  Engine::Meter sound{"sound", 1333, now};
  mc::rt::Meter<4> loopTime{"screen", 16667, now};
  mc::rt::Governor gov;
  TaskHandle_t soundTask = nullptr;
  mc::rt::Arena* arena = nullptr;  // the sound task's (main.cpp reserves it at boot; null: the heap's)
  volatile size_t voiceWarmed = 0;  // bytes of the voice's tables moved into internal RAM
  int secControl = -1, secWait = -1, secPcm = -1, secTouch = -1, secField = -1, secDraw = -1;
  // what the loop leaves out (the parts: main.cpp): drawing, and the field (its generations and gestures)
  volatile bool drawOn = true, fieldOn = true;
  // A fixture (the console's "fix N"): N steady notes over the pads and the voice, a grain and a strike every
  // 250 ms, the field's own sound held back; 0 the field again. The same load every time, for a probe.
  volatile int fixWanted = 0;
  volatile int voiceNotesWanted = -1;  // a new count for the voice, taken by the audio task
  bool midi = false;  // MIDI on UART0 at 31250 (prefs "midi"); the console at 115200 when off
  volatile uint8_t volumePct = 40;
  instrument::Finger fingers[5];
  int fingerCount = 0;
  rings::Rings<board::W> rings;
  Preferences* prefs = nullptr;
  void (*enterTest)() = nullptr;
  const char* version = "";  // the firmware's, for the about page
  // The about page (the sound ring's "about"): the name, the version, the project's link as text and as a QR
  // code, drawn once over the whole screen while the sound and the field go on; a touch that lifts closes it
  static constexpr const char* URL = "https://github.com/yggi/microcell";
  bool about = false, aboutDrawn = false, aboutTouched = false;
  uint8_t light = 100;  // the backlight, percent above BL_FLOOR
  bool soundDirty = false;  // a sound knob turned: kept in Preferences once the ring closes
  bool voiceDirty = false;  // a macro's knob turned: the same
  living::Macros macros;    // the voice's: yours, and the field's pull on them
  uint32_t fieldSeen = 0;
  float macrosSent[living::MACROS] = {-1, -1, -1, -1, -1};
  Engine::Macros macroShared;
  volatile bool macroFresh = false;
  volatile float bendShared = 0;  // the pinch's bend, for the sound task
  uint32_t lastLoop = 0;
  uint32_t idleSince = 0;  // the last touch: hints and demos wait for a quiet field after it
  uint16_t scaleColour[12] = {};  // the wheel's colour of each semitone over the key
  float wave[instrument::CELLS] = {};  // each cell's lag behind the breath, from the field's middle
  // the rings over the field this frame: fingers, a tap's ripple, a demo's ghosts
  struct Mark {
    int16_t x, y, r;
    uint16_t colour;
    bool operator==(const Mark& o) const { return x == o.x && y == o.y && r == o.r && colour == o.colour; }
  };
  static constexpr int MARKS = 12;
  Mark marks[MARKS];
  int markCount = 0;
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
      in.echoes = prefs->getBool("room", true);
      uint8_t m[living::MACROS + 1];
      if (prefs->isKey("macros") && prefs->getBytesLength("macros") == sizeof(m) && prefs->getBytes("macros", m, sizeof(m))) {
        for (int i = 0; i < living::MACROS; ++i) macros.set[i] = macros.now[i] = (m[i] > 100 ? 100 : m[i]) / 100.0f;
        macros.life = (m[living::MACROS] > 100 ? 100 : m[living::MACROS]) / 100.0f;
      }
      uint8_t dk[rings::DRUM_KNOBS];
      if (prefs->isKey("drums") && prefs->getBytesLength("drums") == sizeof(dk) && prefs->getBytes("drums", dk, sizeof(dk)))
        for (int i = 0; i < rings::DRUM_KNOBS; ++i) in.drumKnob[i] = (dk[i] > 100 ? 100 : dk[i]) / 100.0f;
      in.melody = std::min<uint8_t>(100, prefs->getUChar("melody", 100)) / 100.0f;
    }
    levelsSeen = in.levelsVersion;
    board::backlight(duty());
    colours();
    // internal RAM, as its comment says: a plain new of its size would land in PSRAM, too slow for the sound
    void* mem = heap_caps_malloc(sizeof(Engine), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    engine = mem ? new (mem) Engine() : new Engine();
    // the pads now; the voice in the sound task, on core 1: its first set-up builds the cells library's wave
    // tables, seconds of work that would starve core 0's watchdog here (setup and loop run on core 0)
    engine->beginPads();
    if (prefs) engine->setVoiceNotes(prefs->getUChar("voice", 4));
    sound.setWindow(188);  // a quarter of a second
    // a block of 4 ms or more (three blocks' time) kept section by section, with the allocations made on core 1 in it
    sound.setStall(4000);
    sound.setCounter("allocations", mc::rt::memory::core1Events);
    loopTime.setStall(100000);
    secControl = sound.add("control"), secPcm = sound.add("pcm"), secWait = sound.add("wait");
    engine->useMeter(sound);
    secTouch = loopTime.add("touch"), secField = loopTime.add("field"), secDraw = loopTime.add("draw");
    loopTime.setWindow(16);
    // what the governor sheds, cheapest to hear first: the voice's tails, the grains' pool to
    // eight, the voice's notes down to two (on the pads instead), the grains to four, the drums thinned, then the
    // voice's last notes
    gov.add("tails", [this](bool s) { return engine->shedTails(s); });
    gov.add("grains", [this](bool s) { return engine->shedGrains(s, 8); });
    gov.add("voice notes", [this](bool s) { return engine->shedVoiceNote(s, 2); });
    gov.add("few grains", [this](bool s) { return engine->shedGrains(s, 4); });
    gov.add("strikes", [this](bool s) { return engine->shedStrikes(s); });
    gov.add("voice", [this](bool s) { return engine->shedVoiceNote(s, 0); });
    publish();
    if (!out.begin(48000, board::I2S_BCK, board::I2S_WS, board::I2S_DOUT, BLOCK, 8)) return false;
    xTaskCreatePinnedToCore(task, "sound", 16384, this, configMAX_PRIORITIES - 2, &soundTask, 1);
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
    if (about) {  // every finger the page's: one landing and lifting closes it
      if (fingerCount) aboutTouched = true;
      else if (aboutTouched) about = false, screen.invalidate();
    }
    const int k = rings.update(fingers, about || aboutTouched ? 0 : fingerCount, now, field, pick);
    if (!fingerCount) aboutTouched = false;
    if (pick.knob >= 0 && pick.delta != 0) turn(rings.open(), pick.knob, pick.delta);
    sound.doing = "saving";
    if (pick.corner != rings::Corner::None && pick.index >= 0) act(pick);
    if (soundDirty && rings.open() == rings::Corner::None) {
      soundDirty = false;
      if (prefs) prefs->putUChar("vol", volumePct), prefs->putUChar("bright", light);
    }
    if (voiceDirty && rings.open() == rings::Corner::None) {
      voiceDirty = false;
      saveMacros();
    }
    if (in.levelsVersion != levelsSeen) levelsSeen = in.levelsVersion, drumsDirty = true;  // a two-finger slide
    if (drumsDirty && rings.open() == rings::Corner::None && !fingerCount) {
      drumsDirty = false;
      saveDrums();
    }
    if (engine) engine->melody = in.melody;
    sound.doing = "idle";
    const uint64_t fieldFrom = Play::now();
    if (midi) midiIn();
    boot(now, k > 0);
    if (fieldOn) {  // (off: the field stands still and rings nothing; the parts' "field")
      if (in.update(field, k, now)) publish();
      ring(in.takeEvents(), now);
    }
    if (midi) midiDue(now);
    // the cells' glow (their size and light) eased over about half a generation, whatever the frame rate
    const uint32_t dt = lastLoop ? now - lastLoop : 20;
    lastLoop = now;
    // the living macros: the field's last count, followed over a breath, to the voice
    if (in.fieldVersion != fieldSeen) fieldSeen = in.fieldVersion, macros.field(in.field, instrument::CELLS);
    macros.update(static_cast<float>(dt), static_cast<float>(in.generationMs) * Inst::BREATH, in.breath(now));
    publishMacros();
    bendShared = in.bend;
    const uint32_t rate = 256u * dt / (in.generationMs * 45 / 100 + 1);
    in.life.fade(static_cast<uint8_t>(rate < 6 ? 6 : rate > 160 ? 160 : rate));
    hints(now, fingerCount > 0);
    loopTime.record(secField, static_cast<uint32_t>(Play::now() - fieldFrom));
    if (!drawOn) return;  // (the parts' "draw": the screen holds its last frame)
    sound.doing = "drawing";
    const uint64_t drawFrom = Play::now();
    if (about) {
      if (!aboutDrawn) drawAbout(d), aboutDrawn = true;
    } else {
      draw(d, now, dt);
    }
    loopTime.record(secDraw, static_cast<uint32_t>(Play::now() - drawFrom));
    sound.doing = "idle";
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

  // The field's own percussion (births struck as an unseen sweep passes) on or off, kept in prefs "perc"
  void setPercussion(bool on) {
    in.percussion = on;
    if (prefs) prefs->putBool("perc", on);
  }
  // The drums' echoes off the field (room.h) on or off, kept in prefs "room"
  void setRoom(bool on) {
    in.echoes = on;
    if (prefs) prefs->putBool("room", on);
  }
  // The voice's notes (0: the pads alone), kept in prefs "voice"
  void setVoiceNotes(int k) {
    if (!engine) return;
    voiceNotesWanted = k;
    if (prefs) prefs->putUChar("voice", static_cast<uint8_t>(k));
  }
  // The voice's notes for now, not kept (-1: back to what is kept)
  void tryVoiceNotes(int k) {
    if (engine) voiceNotesWanted = k >= 0 ? k : prefs ? prefs->getUChar("voice", 4) : 4;
  }
  const char* volatile voiceWhy = nullptr;  // why the voice didn't start (null: it did)
  volatile uint32_t voiceSetupMs = 0;          // how long its set-up took, on core 1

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
      for (int g = 1; g < GESTURES; ++g) {  // a gesture's: from the ground to its colour
        const float u = 0.25f + 0.75f * k / (DOT_LEVELS - 1);
        const auto to = [&](int shift) {
          const int a = (look::GROUND >> shift) & 0xFF, b = (GESTURE_RGB[g] >> shift) & 0xFF;
          return static_cast<uint8_t>(a + (b - a) * u);
        };
        gestureColour[g][k] = lgfx::color565(to(16), to(8), to(0));
      }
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
        if (p.index < rings::VOICE_KNOBS) break;  // the knobs: set as they turned
        in.setMood(p.index - rings::VOICE_KNOBS);
        if (prefs) prefs->putUChar("mood", static_cast<uint8_t>(p.index - rings::VOICE_KNOBS));
        break;
      case rings::Corner::Scale:
        if (p.index >= rings::SCALES) break;  // the drums' knobs: set as they turned
        in.setScale(p.index);
        if (prefs) prefs->putUChar("scale", static_cast<uint8_t>(p.index));
        break;
      case rings::Corner::Sound:
        switch (static_cast<rings::Sound>(p.index)) {
          case rings::Sound::Test:
            if (enterTest) enterTest();
            break;
          case rings::Sound::Midi: setMidi(!midi); break;
          case rings::Sound::About: about = true, aboutDrawn = false, aboutTouched = false; break;
          default: break;  // the knobs: set as they turned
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
    for (int h = 0; h < e.hits; ++h) {  // each strike sends a wave over the ground: a finger's strong, the field's faint
      const auto& s = e.hit[h];
      if (s.cell < 0) continue;
      const int C = Inst::CELL, x = (s.cell % instrument::COLS) * C + C / 2, y = (s.cell / instrument::COLS) * C + C / 2;
      const int corner = Inst::cornerAt(x, y);
      const float level = std::min(1.0f, 2.0f * in.drumKnob[0]);  // the drums' level: their light too
      Wave& w = ripples[waveNext++ % WAVES];
      w.x = static_cast<int16_t>(x), w.y = static_cast<int16_t>(y), w.at = now, w.corner = static_cast<uint8_t>(corner);
      w.amp = (s.finger ? 1.0f : 0.45f) * level, w.still = in.muted[corner];
      const room::Room rm = in.roomAt(s.cell);
      for (int a = 0; a < room::RAYS; ++a) w.ray[a] = static_cast<int16_t>(rm.dist[a] < 0 ? -1 : rm.dist[a] * C);
      w.walls = static_cast<uint8_t>(rm.walls);
      for (int i = 0; i < rm.walls; ++i)
        w.wall[i] = {static_cast<int16_t>(rm.wall[i].angle), static_cast<int16_t>(rm.wall[i].dist * C),
                     static_cast<int16_t>(rm.wall[i].rays * 180 / room::RAYS)};
    }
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
      const auto& s = e.hit[h];
      const int note = s.gm ? s.gm : static_cast<int>(s.pitch + 0.5f);  // a finger drum's GM note
      const float v = s.finger ? s.level / Inst::DRUM_LEVEL : s.level;  // a finger drum's velocity, the centre soft
      const int vel = 20 + static_cast<int>(100.0f * (v > 1 ? 1 : v));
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
  // A knob turned by `delta` of its range: a voice macro's setting or life, the drums' knobs, or the sound's
  void turn(rings::Corner c, int knob, float delta) {
    const auto by = [delta](float v) {
      v += delta;
      return v < 0 ? 0.0f : v > 1 ? 1.0f : v;
    };
    switch (c) {
      case rings::Corner::Voice:
        if (knob < living::MACROS) macros.set[knob] = by(macros.set[knob]);
        else if (knob == static_cast<int>(rings::Macro::Life)) macros.life = by(macros.life);
        voiceDirty = true;
        break;
      case rings::Corner::Scale:
        if (knob >= rings::SCALES && knob < rings::SCALES + rings::DRUM_KNOBS) {
          float& k = in.drumKnob[knob - rings::SCALES];
          k = by(k);
          drumsDirty = true;
        }
        break;
      case rings::Corner::Sound: {
        const auto f = static_cast<rings::Sound>(knob);
        const float now = f == rings::Sound::Volume ? volumePct / 100.0f : f == rings::Sound::Light ? light / 100.0f : in.rate();
        fade(f, by(now));
        break;
      }
      default: break;
    }
  }
  // The drums' knobs, kept in prefs "drums" (five percents), and the melody's level ("melody", a percent)
  bool drumsDirty = false;
  void saveDrums() {
    if (!prefs) return;
    uint8_t m[rings::DRUM_KNOBS];
    for (int i = 0; i < rings::DRUM_KNOBS; ++i) m[i] = static_cast<uint8_t>(in.drumKnob[i] * 100.0f + 0.5f);
    prefs->putBytes("drums", m, sizeof(m));
    prefs->putUChar("melody", static_cast<uint8_t>(in.melody * 100.0f + 0.5f));
  }
  int levelsSeen = 0;

  // A sound knob's value set: the volume, the light or the speed, at once
  void fade(rings::Sound f, float v) {
    const uint8_t pct = static_cast<uint8_t>(v * 100.0f + 0.5f);
    if (f == rings::Sound::Volume && pct != volumePct) volumePct = pct, soundDirty = true;
    if (f == rings::Sound::Light && pct != light) light = pct, soundDirty = true, board::backlight(duty());
    if (f == rings::Sound::Speed) in.setRate(v);
  }

  // The hint line over the field's top, shown only while nobody plays and the field is quiet (or, in an
  // open corner, the name of the item under the finger): while nothing touches for IDLE_MS (and at the
  // start) and the field is empty (the instrument's rest empties it), a ghost hand shows the gestures one by one, each with its word
  static constexpr uint32_t IDLE_MS = 12000, DEMO_MS = 2600, DEMO_GAP_MS = 2200;  // the gap says TOUCH
  const char* hint = nullptr;
  static constexpr const char* TOUCH = "Touch to Play";
  // A gesture the field recognised is named while it plays out (CAPTION_MS): its gesture and its effect
  static constexpr uint32_t CAPTION_MS = 1400;
  char caption[40] = {};
  int captionSeen = 0;
  uint32_t captionAt = 0;
  void hints(uint32_t now, bool touching) {
    if (touching) idleSince = now;  // 0 until the first touch: the start is idle
    quiet = !touching && (!idleSince || now - idleSince >= IDLE_MS) && in.field.alive == 0 && !in.drumsPlaying() && rings.open() == rings::Corner::None;
    if (booting()) {
      hint = nullptr;
      return;
    }
    if (rings.open() != rings::Corner::None) {  // the item under the finger, else what the corner holds
      static const char* const HOLDS[] = {"", "Voice", "Scale - Drums", "Sound", "Scenes"};
      const int h = rings.hotItem();
      hint = h >= 0 ? rings.items()[h].label : HOLDS[static_cast<int>(rings.open())];
      demoAt = 0;
      return;
    }
    if (in.didVersion != captionSeen) {
      captionSeen = in.didVersion, captionAt = now;
      const instrument::DidName& dn = instrument::DID_NAMES[static_cast<int>(in.did)];
      std::snprintf(caption, sizeof(caption), "%s - %s", dn.gesture, dn.effect);
    }
    if (in.did != instrument::Did::None && now - captionAt < CAPTION_MS) {
      demoAt = 0, hint = caption;
      return;
    }
    const bool idle = !touching && (!idleSince || now - idleSince >= IDLE_MS) && in.field.alive == 0;
    if (!idle) {
      demoAt = 0, hint = nullptr;
      return;
    }
    if (!demoAt || static_cast<int32_t>(now - demoAt) >= static_cast<int32_t>(DEMO_MS + DEMO_GAP_MS)) demoAt = now, demo = (demo + 1) % DEMO_COUNT;
    hint = now - demoAt < DEMO_MS ? DEMOS[demo].word : TOUCH;
  }

  // The boot: the device's icon (devices/voxcell/device.md's) grows on the ground square by square from its
  // middle (BOOT_GROW_MS) under the title and "a microcell", held still; from BOOT_LIVE_MS the dream rises
  // under it and the icon and the title fade by BOOT_MS. Never the field's cells (they would sound); the field
  // starts empty. A touch ends it at once.
  static constexpr uint32_t BOOT_GROW_MS = 1500, BOOT_LIVE_MS = 2600, BOOT_MS = 3600;
  static constexpr const char* ICON[16] = {
      "################", "#xxxxxxxxxxxxxx#", "#x++xxxxxxxooxx#", "#x++xxxxxxxooxx#", "#xxxxx--xxxxxxx#", "#xxxx----xxxxxx#",
      "#xxxxx--xxxx++x#", "#xxxxxxxxxxx++x#", "#xoox++xxxxxxxx#", "#xooxx++xxx--xx#", "#xxxxxx++xx--xx#", "#xxxxxxxxxxxxxx#",
      "#xx--xxxxoo++xx#", "#xx--xxxxoo++xx#", "#xxxxxxxxxxxxxx#", "################"};
  struct BootCell {
    uint8_t col, row, degree;
  };
  BootCell bootCells[256];
  int bootCount = 0, bootShown = 0;
  uint32_t bootAt = 0;
  bool bootDone = false;
  bool booting() const { return !bootDone; }
  void bootIcon() {
    bootCount = 0;
    for (int r = 0; r < 16; ++r)
      for (int c = 0; c < 16; ++c) {
        const char ch = ICON[r][c];
        if (ch == 'x' || ch == '.') continue;  // the icon's ground: empty field
        const uint8_t degree = ch == '#' ? 0 : ch == '+' ? 2 : ch == 'o' ? 4 : 1;
        bootCells[bootCount++] = {static_cast<uint8_t>(c + 4), static_cast<uint8_t>(r + 2), degree};
      }
    const auto dist = [](const BootCell& b) {
      const float dx = b.col - 11.5f, dy = b.row - 9.5f;
      return dx * dx + dy * dy;
    };
    for (int i = 1; i < bootCount; ++i)  // nearest the middle first
      for (int j = i; j > 0 && dist(bootCells[j]) < dist(bootCells[j - 1]); --j) std::swap(bootCells[j], bootCells[j - 1]);
  }
  void boot(uint32_t now, bool touched) {
    if (bootDone) return;
    if (!bootAt) bootAt = now ? now : 1, bootIcon(), dream.seed(static_cast<uint32_t>(esp_timer_get_time()));
    const uint32_t t = now - bootAt;
    bootShown = touched || t >= BOOT_GROW_MS ? bootCount : static_cast<int>(static_cast<int64_t>(bootCount) * t / BOOT_GROW_MS);
    bootFade = t <= BOOT_LIVE_MS ? 1.0f : std::max(0.0f, static_cast<float>(BOOT_MS - t) / (BOOT_MS - BOOT_LIVE_MS));
    if (touched || t >= BOOT_MS) bootDone = true, bootShown = 0;
  }
  float bootFade = 1;  // the icon's light
  int bootDrawn = -1;
  float bootFadeDrawn = -1;

  // The dream (lib microcell/screen/dream.h) on the empty ground while nothing plays (no cell alive, no drums): it rises as the screen goes idle (after the boot,
  // and IDLE_MS after the last touch once the field is empty), zooms on, and on a touch slows to a stop where it
  // is and sinks back into the ground. Drawn whole at DREAM_MS a frame at most, only while it moves or fades.
  static constexpr uint32_t DREAM_MS = 33;
  mc::screen::dream::Dream dream, dreamShown;
  float dreamLight = 0, dreamLightShown = 0;
  uint32_t dreamAt = 0;
  bool quiet = false;  // idle by hints()' measure, the rings closed
  // Whether the whole screen redraws for the dream this frame
  bool dreamFrame(uint32_t now, uint32_t dt) {
    const bool run = quiet || (booting() && now - bootAt >= BOOT_LIVE_MS);
    dream.update(static_cast<float>(dt), run);
    const float want = run ? 1.0f : 0.0f;
    dreamLight += (want - dreamLight) * (1.0f - std::exp(-static_cast<float>(dt) / (run ? 1200.0f : 900.0f)));
    if (!run && dreamLight < 0.01f) dreamLight = 0;
    const bool moved = dream.f != dreamShown.f || dream.depth != dreamShown.depth || std::fabs(dreamLight - dreamLightShown) > 0.004f ||
                       (dreamLight == 0 && dreamLightShown != 0);
    if (!moved || (dreamLight == 0 && dreamLightShown == 0) || now - dreamAt < DREAM_MS) return false;
    dreamAt = now, dreamShown = dream, dreamLightShown = dreamLight;
    return true;
  }

  // A demo: a ghost hand of n fingers moving from one place to another (two or more on a line `span`
  // apart, turned `turn` degrees), each finger a ring; `taps` quick touches instead of a held one
  struct Demo {
    const char* word;
    uint8_t n, taps;
    int16_t x0, y0, x1, y1, span0, span1, turn0, turn1;
  };
  static constexpr Demo DEMOS[] = {
      {"Tap - Drum", 1, 1, 240, 260, 240, 260, 0, 0, 0, 0},
      {"Hold - Spawn", 1, 0, 300, 200, 300, 200, 0, 0, 0, 0},
      {"Hold and Drag - Draw, Hurry", 1, 0, 120, 300, 360, 220, 0, 0, 0, 0},
      {"Two-Finger Slide - Levels", 2, 0, 160, 300, 320, 300, 80, 80, 0, 0},
      {"Two-Finger Hold - Mute", 2, 0, 120, 360, 120, 360, 60, 60, 0, 0},
      {"Spread - Tempo, Bend", 2, 0, 240, 260, 240, 260, 80, 220, 0, 0},
      {"Twist - Key", 2, 0, 240, 260, 240, 260, 160, 160, 0, 60},
      {"Swipe - Exhale (twice: Clear)", 3, 0, 240, 160, 240, 360, 160, 160, 0, 0},
      {"Palm - Freeze", 4, 0, 240, 260, 240, 260, 220, 220, 0, 0},
      {"Tap a Beat - Drums", 1, 3, 120, 360, 120, 360, 0, 0, 0, 0},
      {"Corners - Voice", 1, 0, 36, 36, 36, 36, 0, 0, 0, 0},
      {"Corners - Scale, Drums", 1, 0, 444, 36, 444, 36, 0, 0, 0, 0},
      {"Corners - Sound", 1, 0, 36, 444, 36, 444, 0, 0, 0, 0},
      {"Corners - Scenes", 1, 0, 444, 444, 444, 444, 0, 0, 0, 0},
  };
  static constexpr int DEMO_COUNT = sizeof(DEMOS) / sizeof(DEMOS[0]);

  // This frame's rings: the fingers (in their colour, larger as they press), a tap's ripple, a demo
  void markUp(uint32_t now) {
    markCount = 0;
    if (slide > 0) return;  // a ring out: its own feedback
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
      if (k > 110 && markCount < MARKS)  // and a second, after it
        marks[markCount++] = {static_cast<int16_t>(in.tapX), static_cast<int16_t>(in.tapY), static_cast<int16_t>(10 + (k - 110) / 7),
                              colour565[in.tapColour % instrument::MAX_DEGREES][band][std::max(2, 12 - (k - 110) / 25)]};
    }
    if (n || !demoAt) return;
    const uint32_t t = now - demoAt;
    if (t >= DEMO_MS) return;
    const Demo& dm = DEMOS[demo];
    const float k = static_cast<float>(t) / DEMO_MS;
    if (dm.taps) {  // quick touches: 0.2 s each, 0.15 s apart, from 0.2 s in
      for (int i = 0; i < dm.taps; ++i) {
        const int from = 200 + i * 350;
        if (markCount >= MARKS - 1) break;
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
      if (dm.n >= 4) {  // a palm: four round the middle
        const float a = (i * 60 - 180) / 57.2957795f;
        px += span / 2 * std::cos(a), py += span / 2 * std::sin(a) * 0.8f;
      } else if (dm.n > 1) {
        const float along = span * (static_cast<float>(i) / (dm.n - 1) - 0.5f);
        px += along * std::cos(turn), py += along * std::sin(turn);
      }
      marks[markCount++] = {static_cast<int16_t>(px), static_cast<int16_t>(py), static_cast<int16_t>(hold ? 22 + 12 * k : 22), GHOST};
    }
  }

  // A strike's wave (ring() records them): a circle running out from where it struck, WAVE_PX a second for
  // WAVE_MS, in its corner's colour, as solid arcs: each of the room's rays (room.h) carries its piece of the circle
  // until it meets a living cell, where the piece stops; past each wall the wave comes back as an arc round the
  // wall's mirror image of the strike (where its echo comes from), turned back toward it. In a muted quadrant the
  // circle stands where it was struck, fading.
  static constexpr uint32_t WAVE_MS = 1600;
  static constexpr float WAVE_PX = 300;
  static constexpr int WAVE_SHAPES = 40;  // of the overlay's: the newest waves first
  struct Wave {
    int16_t x, y;
    uint32_t at;
    uint8_t corner;
    float amp;
    bool still;
    int16_t ray[room::RAYS];  // pixels each ray runs before a wall (-1: out of the field)
    struct Wall {
      int16_t angle, dist, half;  // degrees, pixels, degrees either side
    } wall[room::MAX_WALLS];
    uint8_t walls;
  };
  static constexpr int WAVES = 8;
  Wave ripples[WAVES] = {};
  uint32_t waveNext = 0;
  // Arc shapes, `from` to `to` degrees (either may pass 360: split there), `w` thick, outer radius r
  void arcs(int x, int y, float r, int w, float from, float to, uint16_t col) {
    if (r < w + 1 || to <= from) return;
    from = std::fmod(from + 720.0f, 360.0f), to = from + std::fmin(to - from, 359.0f);
    const float end = std::fmin(to, 360.0f);
    for (int part = 0; part < 2; ++part) {
      const float a0 = part ? 0.0f : from, a1 = part ? to - 360.0f : end;
      if (a1 <= a0) continue;
      Shape& s = add(Shape::Arc, col);
      s.x = static_cast<int16_t>(x), s.y = static_cast<int16_t>(y), s.r = static_cast<int16_t>(r), s.w = static_cast<uint8_t>(w);
      s.x2 = static_cast<int16_t>(a0), s.y2 = static_cast<int16_t>(std::ceil(a1));
    }
  }
  void waveShapes(uint32_t now) {
    const int first = screen.shapeCount();
    static constexpr float STEP = 360.0f / room::RAYS;
    for (int n = 0; n < WAVES; ++n) {
      const Wave& w = ripples[(waveNext + WAVES - 1 - n) % WAVES];  // the newest first
      if (!w.at || now - w.at >= WAVE_MS || screen.shapeCount() - first >= WAVE_SHAPES) continue;
      const float age = static_cast<float>(now - w.at), fade = 1.0f - age / WAVE_MS;
      const int k = static_cast<int>(fade * w.amp * (DOT_LEVELS - 1) + 0.5f);
      if (k <= 0) continue;
      const uint16_t col = gestureColour[DIDS + w.corner][k > DOT_LEVELS - 1 ? DOT_LEVELS - 1 : k];
      if (w.still) {
        arcs(w.x, w.y, 18, 2, 0, 360, col);
        continue;
      }
      const float r = WAVE_PX * age / 1000.0f;
      // the circle's pieces still in the open: runs of rays it hasn't passed the wall of
      int start = 0;
      while (start < room::RAYS && !(w.ray[start] >= 0 && r >= w.ray[start])) ++start;  // from a blocked ray, if any
      if (start == room::RAYS) {
        arcs(w.x, w.y, r, 3, 0, 360, col);
      } else {
        for (int a = 0; a < room::RAYS;) {
          const int i = (start + a) % room::RAYS;
          if (w.ray[i] >= 0 && r >= w.ray[i]) {
            ++a;
            continue;
          }
          int run = 0;
          while (a + run < room::RAYS) {
            const int j = (start + a + run) % room::RAYS;
            if (w.ray[j] >= 0 && r >= w.ray[j]) break;
            ++run;
          }
          arcs(w.x, w.y, r, 3, (i - 0.5f) * STEP, (i + run - 0.5f) * STEP, col);
          a += run;
        }
      }
      // back from each wall it has reached: round the strike's mirror image in it, a little dimmer
      const uint16_t back = gestureColour[DIDS + w.corner][std::max(1, k * 2 / 3)];
      for (int i = 0; i < w.walls; ++i) {
        const auto& wl = w.wall[i];
        if (r <= wl.dist || r > wl.dist + WAVE_PX) continue;
        const float th = wl.angle / 57.2957795f;
        const int ix = static_cast<int>(w.x + 2.0f * wl.dist * std::cos(th)), iy = static_cast<int>(w.y + 2.0f * wl.dist * std::sin(th));
        const float toward = static_cast<float>(wl.angle) + 180.0f;
        arcs(ix, iy, r, 2, toward - wl.half, toward + wl.half, back);
      }
    }
  }

  // ---------------------------------------------------------------------------------------------
  // The screen: three layers, composed tile by tile.
  //   ground   the background, and a faint dot in each empty cell, its light drifting in a slow wave
  //            across the field (DRIFT_MS a lap)
  //   field    the living cells' squares, breathing (dimmed while a ring is out)
  //   overlay  the drums' waves (arcs stopping at the cells, arcs coming back from them), the corner ring
  //            sliding out of its corner (SLIDE_MS), the hint, the fingers' rings, a demo's ghosts, an error line
  // Each frame every layer says what it wants: each cell its square or its dot, the overlay a list of
  // shapes. A tile whose cells or shapes differ from what it shows is drawn whole into a sprite in
  // internal RAM, layer over layer, and pushed in one go: nothing a layer drew is left behind when it
  // moves, and nothing is seen half drawn.
  static constexpr int TILE = 40, TILES = board::W / TILE, CPT = TILE / Inst::CELL;  // CPT: cells a tile's side
  static constexpr uint32_t DRIFT_MS = 24000, SLIDE_MS = 220;
  static constexpr int DOT_LEVELS = 8;
  uint16_t dotColour[DOT_LEVELS] = {};
  // A gesture the field recognised, shown on the ground: a pattern of its own in a colour of its own, from where it
  // happened, fading over GESTURE_MS. A dot it lights is a LIT look: its kind << 8 | level.
  static constexpr uint32_t GESTURE_MS = 1400;
  // A drum's wave lights dots in its corner's colour (the kinds after the gestures')
  static constexpr int DIDS = instrument::DIDS, GESTURES = DIDS + 4;  // instrument::Did's, then perc::Corner's
  static constexpr uint32_t GESTURE_RGB[GESTURES] = {0,        0x7CF29A, 0xF2B45A, 0x5AD6F2, 0xB98CF2, 0xDCE8FF, 0x9CD8FF, 0xFF9C6A,
                                                     0xFF5A78, 0xFFD25A, 0x9CF2C8, 0x7CB8F2, 0x5A6A8C, 0xF2F2DC,
                                                     0xFF6A5A, 0xF2E6C8, 0x7CE0FF, 0xB0F27C};
  int gestureDX = 0, gestureDY = 0;
  uint16_t gestureColour[GESTURES][DOT_LEVELS] = {};
  int gestureSeen = 0;
  uint32_t gestureAt = 0;
  instrument::Did gestureKind = instrument::Did::None;
  int gestureX = 0, gestureY = 0;
  lgfx::LGFX_Sprite* tile = nullptr;  // TILE x TILE, 16 bits, internal RAM
  // A cell's look for the compositor: a square (its size and colour), a ground dot (its level), or a gesture's or a
  // drum wave's dot (its kind and level); 0 nothing
  static constexpr uint32_t SQUARE = 1u << 30, DOT = 2u << 30, LIT = 3u << 30;
  static uint32_t square(int size, uint16_t colour) { return SQUARE | static_cast<uint32_t>(size) << 16 | colour; }

  // The overlay's shapes and the cells' looks, composed tile by tile (lib microcell/screen/compositor.h)
  using Shape = mc::screen::Shape;
  // A Custom shape's kinds: an item's icon (tag its corner, w its item), a scene's thumbnail (w its slot), a knob (w its
  // hue, x2 its value and y2 its setting in thousandths, tag 1 when hot; r its reach, KNOB_REACH past the knob), a
  // button (colour its body, tag 1 hot, 2 current; r its reach, BUTTON_REACH past it), a halo (x2 the circle it is
  // round, w its width)
  enum Custom : uint8_t { CUSTOM_ICON, CUSTOM_THUMB, CUSTOM_KNOB, CUSTOM_BUTTON, CUSTOM_HALO };
  static constexpr int KNOB_REACH = 10, BUTTON_REACH = 12;
  mc::screen::Compositor<board::W, board::H, TILE, Inst::CELL, 72> screen;
  Shape& add(Shape::Kind k, uint16_t colour) { return screen.add(k, colour); }
  Shape& custom(Custom kind, int16_t x, int16_t y, int16_t reach) {
    Shape& s = add(Shape::Custom, 0);
    s.index = kind, s.x = x, s.y = y, s.r = reach;
    return s;
  }
  Shape& icon(int corner, int item, uint16_t colour) {
    Shape& s = add(Shape::Custom, colour);
    s.index = CUSTOM_ICON, s.tag = static_cast<uint8_t>(corner), s.w = static_cast<uint8_t>(item);
    return s;
  }

  // The ring as it slides: what it was opened with, kept while it slides back in after closing
  float slide = 0;  // 0 in its corner, 1 all the way out
  rings::Corner slid = rings::Corner::None;
  rings::Item slidItems[rings::MAX_ITEMS];
  int slidCount = 0, slidHot = -1;
  instrument::Scene* scenes = nullptr;  // the kept scenes, read once as the scenes' ring opens (PSRAM)
  bool sceneKept[8] = {};
  void slideRing(uint32_t dt) {
    const rings::Corner c = rings.open();
    if (c != rings::Corner::None) {
      if (c != slid) {
        slid = c, slide = 0;
        if (c == rings::Corner::Scenes) readScenes();
      }
      slidCount = rings.count(), slidHot = rings.hotItem();
      for (int i = 0; i < slidCount; ++i) slidItems[i] = rings.items()[i];
      slide = std::min(1.0f, slide + static_cast<float>(dt) / SLIDE_MS);
    } else if (slide > 0) {
      slidHot = -1;
      slide = std::max(0.0f, slide - static_cast<float>(dt) / SLIDE_MS);
      if (slide == 0) slid = rings::Corner::None;
    }
  }
  void readScenes() {
    if (!scenes) scenes = static_cast<instrument::Scene*>(heap_caps_malloc(8 * sizeof(instrument::Scene), MALLOC_CAP_SPIRAM));
    for (int i = 0; i < 8; ++i) {
      char key[8];
      std::snprintf(key, sizeof(key), "scene%d", i);
      sceneKept[i] = scenes && prefs && prefs->isKey(key) && prefs->getBytesLength(key) == sizeof(instrument::Scene) &&
                     prefs->getBytes(key, &scenes[i], sizeof(instrument::Scene));
    }
  }

  // a knob's arc: from KNOB_FROM degrees (0: to the right, clockwise), KNOB_SWEEP round, as rings turns it
  static constexpr int KNOB_FROM = 120, KNOB_SWEEP = static_cast<int>(rings::Rings<board::W>::KNOB_SWEEP);

  // The ring's shapes, `e` of the way out of its corner (eased)
  void ringShapes() {
    if (slide <= 0) return;
    const float k = 1.0f - slide, e = 1.0f - k * k * k;  // ease out
    const rings::Corner c = slid;
    int cx = c == rings::Corner::Scale || c == rings::Corner::Scenes ? board::W : 0;
    int cy = c == rings::Corner::Sound || c == rings::Corner::Scenes ? board::W : 0;
    int values[rings::MAX_ITEMS], ticks[rings::MAX_ITEMS];
    for (int i = 0; i < rings::MAX_ITEMS; ++i) values[i] = ticks[i] = -1;
    if (c == rings::Corner::Sound) values[0] = volumePct, values[1] = light, values[2] = static_cast<int>(in.rate() * 100.0f + 0.5f);
    if (c == rings::Corner::Voice) {
      for (int f = 0; f < living::MACROS; ++f)
        values[f] = static_cast<int>(macros.now[f] * 100.0f + 0.5f), ticks[f] = static_cast<int>(macros.set[f] * 100.0f + 0.5f);
      values[living::MACROS] = static_cast<int>(macros.life * 100.0f + 0.5f);
    }
    if (c == rings::Corner::Scale)
      for (int k = 0; k < rings::DRUM_KNOBS; ++k) values[rings::SCALES + k] = static_cast<int>(in.drumKnob[k] * 100.0f + 0.5f);
    int current = -1;
    if (c == rings::Corner::Voice) current = in.moodIndex + rings::VOICE_KNOBS;
    if (c == rings::Corner::Scale) current = in.scaleIndex;
    if (c == rings::Corner::Sound && midi) current = static_cast<int>(rings::Sound::Midi);
    for (int i = 0; i < slidCount; ++i) {
      const rings::Item& it = slidItems[i];
      const bool hot = i == slidHot;
      if (it.knob) {  // a knob: a bevelled disc, its range a segmented track, its value lit rising to a pointer, your
                      // setting a tick; hot, a halo and its value in figures in the middle
        const int16_t x = static_cast<int16_t>(cx + (it.x - cx) * e), y = static_cast<int16_t>(cy + (it.y - cy) * e);
        const int16_t r = static_cast<int16_t>(std::max(4.0f, (hot ? it.r + 4 : it.r) * e));
        const int hue = (c == rings::Corner::Voice ? i : i * 2) % in.scale.count;
        Shape& k = custom(CUSTOM_KNOB, x, y, static_cast<int16_t>(r + KNOB_REACH));
        k.w = static_cast<uint8_t>(hue), k.tag = hot ? 1 : 0;
        k.x2 = static_cast<int16_t>(10 * std::max(0, values[i])), k.y2 = static_cast<int16_t>(ticks[i] >= 0 ? 10 * ticks[i] : -1);
        if (hot && e > 0.9f && values[i] >= 0) {  // turning: its value where its icon was
          static char figures[rings::MAX_ITEMS][5];
          std::snprintf(figures[i], sizeof(figures[i]), "%d", values[i]);
          Shape& t = add(Shape::Text, 0xFFFF);
          t.x = x, t.y = y, t.r = static_cast<int16_t>(r - 8), t.text = figures[i], t.index = 1;
          continue;
        }
        if (c == rings::Corner::Scale) {  // the drums' knobs say their names
          Shape& t = add(Shape::Text, hot ? 0xFFFF : 0xB596);
          t.x = x, t.y = y, t.r = static_cast<int16_t>(r - 6), t.text = it.label, t.index = 1;
        } else {
          Shape& ic = icon(static_cast<int>(c), i, hot ? 0xFFFF : 0xB596);
          ic.x = x, ic.y = y, ic.r = static_cast<int16_t>(r * 1.1f);
        }
        continue;
      }
      const int16_t x = static_cast<int16_t>(cx + (it.x - cx) * e), y = static_cast<int16_t>(cy + (it.y - cy) * e);
      const int16_t r = static_cast<int16_t>(std::max(4.0f, (hot ? it.r + 8 : it.r) * e));
      const uint16_t col = colour565[i % in.scale.count][2][hot ? 13 : 8];
      if (c == rings::Corner::Scenes) {
        Shape& disc = add(Shape::Disc, sceneKept[i] ? 0x18E3 : ground);
        disc.x = x, disc.y = y, disc.r = r;
        Shape& rim = add(Shape::Ring, col);
        rim.x = x, rim.y = y, rim.r = r;
        if (sceneKept[i] && e > 0.9f) {
          Shape& th = add(Shape::Custom, 0);
          th.x = x, th.y = y, th.r = instrument::COLS, th.index = CUSTOM_THUMB, th.w = static_cast<uint8_t>(i);
        } else {
          const int16_t p = static_cast<int16_t>(8 * e);
          Shape& h = add(Shape::Band, col);
          h.x = x - p, h.y = y, h.x2 = x + p, h.y2 = y, h.w = 3;
          Shape& v = add(Shape::Band, col);
          v.x = x, v.y = y - p, v.x2 = x, v.y2 = y + p, v.w = 3;
        }
        if (hot && rings.keeping() > 0) {
          Shape& arc = add(Shape::Arc, 0xFFFF);
          arc.x = x, arc.y = y, arc.r = static_cast<int16_t>(r + 10), arc.x2 = -90, arc.y2 = static_cast<int16_t>(-90 + 360 * rings.keeping()), arc.w = 4;
        }
        continue;
      }
      Shape& b = custom(CUSTOM_BUTTON, x, y, static_cast<int16_t>(r + BUTTON_REACH));
      b.colour = c == rings::Corner::Scale ? 0x18E3 : col, b.tag = (hot ? 1 : 0) | (i == current ? 2 : 0);
      Shape& ic = icon(static_cast<int>(c), i, 0xFFFF);
      ic.x = x, ic.y = y, ic.r = r;
    }
  }

  // This frame's overlay
  void overlay(lgfx::LGFX_Device& d, uint32_t now) {
    screen.clearShapes();
    waveShapes(now);
    ringShapes();
    if (booting()) {  // the title under the icon, fading in and out
      const uint32_t t = now - bootAt;
      const float in0 = std::min(1.0f, std::max(0.0f, (static_cast<float>(t) - 300.0f) / 600.0f));
      const float out = std::min(1.0f, std::max(0.0f, static_cast<float>(BOOT_MS - t) / 800.0f));
      const auto grey = [&](float k, int to) {
        const auto ch = [&](int shift) {
          const int g = (look::GROUND >> shift) & 0xFF;
          return static_cast<uint8_t>(g + (to - g) * k);
        };
        return lgfx::color565(ch(16), ch(8), ch(0));
      };
      const float k = in0 * out;
      if (k > 0) {
        Shape& title = add(Shape::Text, grey(k, 0xF0));
        d.setFont(&fonts::Orbitron_Light_32);
        title.x = board::W / 2, title.y = 404, title.r = static_cast<int16_t>(d.textWidth("Vox-Cell") / 2 + 1), title.text = "Vox-Cell", title.index = 2;
        const float k2 = std::min(1.0f, std::max(0.0f, (static_cast<float>(t) - 700.0f) / 600.0f)) * out;
        Shape& sub = add(Shape::Text, grey(k2, 0xA8));
        d.setFont(&fonts::Roboto_Thin_24);
        sub.x = board::W / 2, sub.y = 446, sub.r = static_cast<int16_t>(d.textWidth("a microcell") / 2 + 1), sub.text = "a microcell";
      }
    }
    // a finger resting in a corner: the corner swells toward its ring, full as it opens
    if (const rings::Corner c = rings.opening(); c != rings::Corner::None && slide <= 0) {
      const float p = rings.openingProgress(now), e = 1.0f - (1.0f - p) * (1.0f - p);
      const int cx = c == rings::Corner::Scale || c == rings::Corner::Scenes ? board::W - 1 : 0;
      const int cy = c == rings::Corner::Sound || c == rings::Corner::Scenes ? board::H - 1 : 0;
      const int hue = static_cast<int>(c) * 3 % in.scale.count;
      const int16_t r = static_cast<int16_t>(10 + (rings::Rings<board::W>::ZONE + 36) * e);
      Shape& glow = add(Shape::Disc, colour565[hue][2][2 + static_cast<int>(3 * e)]);
      glow.x = static_cast<int16_t>(cx), glow.y = static_cast<int16_t>(cy), glow.r = r;
      Shape& rim = add(Shape::Ring, colour565[hue][2][9 + static_cast<int>(6 * e)]);
      rim.x = static_cast<int16_t>(cx), rim.y = static_cast<int16_t>(cy), rim.r = r;
      Shape& light = custom(CUSTOM_HALO, static_cast<int16_t>(cx), static_cast<int16_t>(cy), static_cast<int16_t>(r + 14));
      light.x2 = r, light.w = 12, light.colour = colour565[hue][2][9 + static_cast<int>(6 * e)];
      for (int w = 1; w <= 2; ++w) {  // the rings it has yet to fill, faint, ahead of it
        const int16_t ahead = static_cast<int16_t>(r + (rings::Rings<board::W>::ZONE + 36) * (1 - e) * w / 2);
        if (ahead <= r + 6) continue;
        Shape& next = add(Shape::Ring, colour565[hue][2][3 + w]);
        next.x = static_cast<int16_t>(cx), next.y = static_cast<int16_t>(cy), next.r = ahead;
      }
    }
    const char* line = hint;
    if (slide >= 1 && slidHot >= 0 && slidHot < slidCount && slidItems[slidHot].knob) {  // a knob turned: its name
      static char name[24];
      std::snprintf(name, sizeof(name), "%s", slidItems[slidHot].label);
      name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
      line = name;
    }
    if (line) {  // on a dark pill, so it reads over the dream too
      d.setFont(&fonts::Roboto_Thin_24);
      const bool low = line != hint && (slid == rings::Corner::Voice || slid == rings::Corner::Scale);  // away from its ring
      const int16_t half = static_cast<int16_t>(d.textWidth(line) / 2 + 1), y = low ? board::H - Inst::CELL - 2 : Inst::CELL + 2;
      Shape& back = add(Shape::Band, 0x0841);
      back.x = static_cast<int16_t>(board::W / 2 - half - 12), back.y = y, back.x2 = static_cast<int16_t>(board::W / 2 + half + 12), back.y2 = y;
      back.w = 34;
      for (int end : {-1, 1}) {  // its ends round: a pill
        Shape& cap = add(Shape::Disc, 0x0841);
        cap.x = static_cast<int16_t>(board::W / 2 + end * (half + 12)), cap.y = y, cap.r = 17;
      }
      Shape& t = add(Shape::Text, 0xFFFF);
      t.x = board::W / 2, t.y = y, t.r = half, t.text = line;
    }
    const char* error = !out.running() ? "no sound" : voiceWhy ? "no voice" : nullptr;
    if (error) {
      static char line[96];
      std::snprintf(line, sizeof(line), "%s: %s", error, !out.running() ? out.error() : voiceWhy);
      Shape& t = add(Shape::Text, 0xFFFF);
      d.setFont(&fonts::Font2);
      t.x = board::W / 2, t.y = board::H - 10, t.r = static_cast<int16_t>(d.textWidth(line) / 2 + 1), t.text = line, t.index = 1;
    } else if (gov.health() == mc::rt::Health::Late || gov.depth() > 0) {
      // the governor's word: the sound broke up (underruns), or it plays cheaper to keep it whole
      static char said[2][64];  // (two, taken in turn as it changes: the compositor knows a text by its pointer)
      static int at = 0;
      char now[64];
      if (gov.health() == mc::rt::Health::Late)
        std::snprintf(now, sizeof(now), "sound late: %lu underruns", static_cast<unsigned long>(gov.underruns()));
      else
        std::snprintf(now, sizeof(now), "sound eased: %d step%s shed, load %d%%", gov.depth(), gov.depth() > 1 ? "s" : "",
                      static_cast<int>(gov.load() * 100 + 0.5f));
      if (std::strcmp(now, said[at]) != 0) at ^= 1, std::memcpy(said[at], now, sizeof(now));
      Shape& t = add(Shape::Text, gov.health() == mc::rt::Health::Late ? 0xFA49 : 0xFD20);
      d.setFont(&fonts::Font2);
      t.x = board::W / 2, t.y = board::H - 10, t.r = static_cast<int16_t>(d.textWidth(said[at]) / 2 + 1), t.text = said[at], t.index = 1;
    }
    for (int m = 0; m < markCount; ++m) {  // each with a soft light round it
      Shape& h = custom(CUSTOM_HALO, marks[m].x, marks[m].y, static_cast<int16_t>(marks[m].r + 8));
      h.x2 = marks[m].r, h.w = 7, h.colour = marks[m].colour;
      Shape& s = add(Shape::Ring, marks[m].colour);
      s.x = marks[m].x, s.y = marks[m].y, s.r = marks[m].r;
    }
  }

  // What the ground and the field want of each cell: its square (size and colour) or its dot
  // How a gesture lights the dot of column c, row r, `age` (0 to 1) after it: a level, 0 for none
  int gestureLevel(int c, int r, float age) const {
    const int C = Inst::CELL;
    const float x = c * C + C / 2 - gestureX, y = r * C + C / 2 - gestureY, dist = std::sqrt(x * x + y * y);
    const float fade = 1.0f - age, front = age * 560.0f;
    const auto band = [&](float d, float width) {  // 1 on the front, falling behind it
      const float b = front - d;
      return b < 0 || b > width ? 0.0f : 1.0f - b / width;
    };
    float k = 0;
    switch (gestureKind) {
      case instrument::Did::Glider:  // diagonal stripes running out
        if ((c + r) % 3 == 0) k = band(dist, 160);
        break;
      case instrument::Did::Brush:  // a disc under the finger, swelling once
        k = dist < 40 + 60 * age ? 1.0f - dist / (100 + 60 * age) : 0;
        break;
      case instrument::Did::Rate:  // rings, out from the hand
        if (static_cast<int>(dist / 24) % 2 == 0) k = band(dist, 240);
        break;
      case instrument::Did::Key: {  // spokes turning round the hand
        const float a = std::atan2(y, x) / 6.2831853f + 0.5f + age * 0.25f;
        if (static_cast<int>(a * 16) % 2 == 0) k = band(dist, 220);
        break;
      }
      case instrument::Did::Exhale: {  // a wide wave across the field, the way the hand swept
        const float len = std::sqrt(static_cast<float>(gestureDX * gestureDX + gestureDY * gestureDY));
        const float ux = len > 0 ? gestureDX / len : 1.0f, uy = len > 0 ? gestureDY / len : 0.0f;
        // (its front from behind the hand, across the whole field: 480 px back to 480 px ahead)
        const float b = age * 1200.0f - (x * ux + y * uy + 480.0f);
        k = b < 0 || b > 260.0f ? 0.0f : 1.0f - b / 260.0f;
        if ((c + r) % 2) k *= 0.5f;
        break;
      }
      case instrument::Did::Clear: {  // the field drained: a red ring closing in on the hand from the edges
        const float edge = 680.0f * (1.0f - age);
        k = dist <= edge && dist > edge - 140.0f ? 1.0f - (edge - dist) / 140.0f : 0.0f;
        break;
      }
      case instrument::Did::Seed:  // a small ripple round the seed
        k = band(dist, 50) * (dist < 140 ? 1.0f : 0.0f);
        break;
      case instrument::Did::Drums:  // a checkered ripple from the third tap
        if ((c / 2 + r / 2) % 2 == 0) k = band(dist, 200);
        break;
      case instrument::Did::Mute:
      case instrument::Did::Unmute: {  // the held quadrant's grid: fading out (mute) or swelling in (unmute)
        const int h = instrument::COLS / 2, gc = gestureX / C >= h, gr = gestureY / C >= h;
        if ((c >= h) == gc && (r >= h) == gr && (c + r) % 2 == 0)
          k = gestureKind == instrument::Did::Mute ? 1.0f : age < 0.3f ? age / 0.3f : 1.0f;
        break;
      }
      case instrument::Did::Levels:  // a cross through the hand: across the melody's level, up and down the drums'
        if (std::fabs(y) < C * 0.6f) k = in.melody;
        else if (std::fabs(x) < C * 0.6f) k = std::min(1.0f, 2.0f * in.drumKnob[0]);
        break;
      case instrument::Did::Freeze:
      case instrument::Did::Thaw:  // the whole field's grid, at once
        if (c % 2 == 0 && r % 2 == 0) k = 1;
        break;
      default: break;
    }
    const int level = static_cast<int>(k * fade * (DOT_LEVELS - 1) + 0.5f);
    return level < 0 ? 0 : level > DOT_LEVELS - 1 ? DOT_LEVELS - 1 : level;
  }

  void want(uint32_t now) {
    const bool dim = slide > 0;
    if (in.didVersion != gestureSeen) {
      gestureSeen = in.didVersion, gestureAt = now, gestureKind = in.did, gestureX = in.didX, gestureY = in.didY;
      gestureDX = in.didDX, gestureDY = in.didDY;
    }
    const float gestureAge = gestureKind != instrument::Did::None && now - gestureAt < GESTURE_MS
                                 ? static_cast<float>(now - gestureAt) / GESTURE_MS : -1.0f;
    const float breath = in.breath(now), drift = static_cast<float>(now % DRIFT_MS) / DRIFT_MS;
    const int C = Inst::CELL;
    for (int i = 0; i < instrument::CELLS; ++i) {
      const int g = in.life.glow[i];
      int size = 0;
      uint16_t col = 0;
      if (g) {  // breathing: a slow swell, a quick lift at the breath's start, the edge behind the middle
        float q = breath - wave[i];
        q -= std::floor(q);
        const float swell = 0.5f - 0.5f * std::cos(6.2831853f * q), lift = std::exp(-q * 10.0f);
        const float grow = 0.86f + 0.1f * swell + 0.06f * lift;
        size = static_cast<int>((2.0f + (C - 2) * g / 255.0f) * grow + 0.5f);
        size = std::min(C - 2, size) & ~1;  // even: centred on the cell
        int k = (g * (in.age[i] >= 8 ? 13 : 16)) >> 8;
        k = 6 + (k > 15 ? 15 : k) * 9 / 15 + static_cast<int>(2.0f * lift + swell);
        k = static_cast<int>(static_cast<float>(k) * (0.3f + 0.7f * in.melody) + 0.5f);  // the melody's level: its light too
        if (dim) k >>= 1;
        col = colour565[in.life.hue[i] % instrument::MAX_DEGREES][Inst::bandOf(i / instrument::COLS)][k > 15 ? 15 : k];
      }
      uint32_t look = size ? square(size, col) : 0;
      if (!size) {
        const int c = i % instrument::COLS, r = i / instrument::COLS;
        const float w = 0.5f + 0.5f * std::sin(6.2831853f * (drift - static_cast<float>(c + r) / (2 * instrument::COLS)));
        look = DOT | static_cast<uint32_t>(1 + static_cast<int>(w * 1.99f));  // 1 or 2: barely there
        if (dim) look = DOT | 1;
        else if (const int k = gestureAge >= 0 ? gestureLevel(c, r, gestureAge) : 0)
          look = LIT | static_cast<uint32_t>(gestureKind) << 8 | static_cast<uint32_t>(k);
      }
      if (dreamLightShown >= 0.3f && look >= DOT) look = 0;  // the ground's dots under the dream: none
      screen.want[i] = look;
    }
  }

  // The compositor's painter: the ground (the dream, else its colour, and the boot's icon), the cells' looks, the
  // overlay's texts (in vox-cell's fonts) and icons, each tile to the panel
  struct Painter {
    Play& p;
    lgfx::LGFX_Device& d;
    void ground(lgfx::LGFX_Sprite& g, int ox, int oy, int size) {
      if (p.dreamLightShown > 0) p.dreamShown.paint(g, ox, oy, size, size, board::W, p.dreamLightShown, look::GROUND);
      else g.fillScreen(p.ground);
      const int C = Inst::CELL, k = static_cast<int>(13 * p.bootFade + 0.5f);
      for (int b = 0; b < p.bootShown && k > 0; ++b) {
        const int x = p.bootCells[b].col * C - ox, y = p.bootCells[b].row * C - oy;
        if (x <= -C || y <= -C || x >= size || y >= size) continue;
        g.fillRect(x + 1, y + 1, C - 2, C - 2, p.colour565[p.bootCells[b].degree % instrument::MAX_DEGREES][2][k]);
      }
    }
    void cell(lgfx::LGFX_Sprite& g, int, uint32_t look, int x, int y) {
      const int C = Inst::CELL;
      switch (look & (3u << 30)) {
        case SQUARE: {
          const int s = static_cast<int>(look >> 16 & 0xFF);
          g.fillRect(x + (C - s) / 2, y + (C - s) / 2, s, s, static_cast<uint16_t>(look));
          break;
        }
        case DOT: g.fillRect(x + C / 2 - 1, y + C / 2 - 1, 2, 2, p.dotColour[look & 7]); break;
        case LIT: g.fillRect(x + C / 2 - 2, y + C / 2 - 2, 4, 4, p.gestureColour[(look >> 8 & 0xFF) % GESTURES][look & 7]); break;
        default: break;
      }
    }
    void text(lgfx::LGFX_Sprite& g, const Shape& s, int x, int y) {
      if (s.index == 2) g.setFont(&fonts::Orbitron_Light_32);
      else if (s.index) g.setFont(&fonts::Font2);
      else g.setFont(&fonts::Roboto_Thin_24);
      g.setTextDatum(lgfx::middle_center);
      g.setTextColor(s.colour);
      g.drawString(s.text, x, y);
    }
    void custom(lgfx::LGFX_Sprite& g, const Shape& s, int x, int y) {
      if (s.index == CUSTOM_ICON) p.icon(g, static_cast<rings::Corner>(s.tag), s.w, x, y, s.r, s.colour);
      else if (s.index == CUSTOM_THUMB && p.scenes) p.thumbnail(g, p.scenes[s.w], x, y);
      else if (s.index == CUSTOM_HALO) mc::screen::halo(g, x, y, s.x2, s.w, s.colour, p.ground, 0.6f);
      else if (s.index == CUSTOM_KNOB) {
        const int r = s.r - KNOB_REACH, hue = s.w % instrument::MAX_DEGREES;
        const uint16_t* c = p.colour565[hue][2];
        if (s.tag & 1) mc::screen::halo(g, x, y, r + 1, 8, c[11], p.ground, 0.8f);
        mc::screen::KnobLook look{c[s.tag & 1 ? 3 : 2], c[s.tag & 1 ? 8 : 6], c[4], c[8], c[15]};
        look.from = KNOB_FROM, look.sweep = KNOB_SWEEP;
        mc::screen::knob(g, x, y, r, s.x2 / 1000.0f, s.y2 < 0 ? -1.0f : s.y2 / 1000.0f, look);
      } else if (s.index == CUSTOM_BUTTON) {
        const int r = s.r - BUTTON_REACH;
        const uint16_t light = mc::screen::blend565(s.colour, 0xFFFF, 0.45f);
        if (s.tag & 1) mc::screen::halo(g, x, y, r + 1, 10, light, p.ground, 0.9f);
        if (s.tag & 2) {  // the one in use: a white rim round it, a gap between
          mc::screen::halo(g, x, y, r + 7, 4, 0xFFFF, p.ground, 0.5f);
          g.drawCircle(x, y, r + 5, 0xFFFF), g.drawCircle(x, y, r + 6, 0xFFFF);
        }
        mc::screen::button(g, x, y, r, {s.colour, light});
      }
    }
    void push(lgfx::LGFX_Sprite& g, int ox, int oy) { g.pushSprite(&d, ox, oy); }
  };

  // The frame: what each layer wants, the tiles where it differs from what they show, drawn
  void draw(lgfx::LGFX_Device& d, uint32_t now, uint32_t dt) {
    if (!tile) {
      tile = new lgfx::LGFX_Sprite(&d);
      tile->setColorDepth(16);
      tile->setPsram(false);
      tile->createSprite(TILE, TILE);
    }
    const bool dreamt = dreamFrame(now, dt);
    if (in.keyVersion != keyDrawn || dreamt || bootShown != bootDrawn || bootFade != bootFadeDrawn) screen.invalidate();
    bootDrawn = bootShown, bootFadeDrawn = bootFade;
    if (in.keyVersion != keyDrawn) colours();
    slideRing(dt);
    markUp(now);
    want(now);
    overlay(d, now);
    Painter painter{*this, d};
    d.startWrite();
    screen.frame(*tile, painter);
    d.endWrite();
  }

  // The about page, whole: the boot's title, the version, the link's QR code and the link as text, a hint at the
  // foot
  void drawAbout(lgfx::LGFX_Device& d) {
    const int W = board::W, H = board::H;
    d.startWrite();
    d.fillScreen(ground);
    d.setTextDatum(lgfx::middle_center);
    d.setTextColor(lgfx::color565(0xF0, 0xF0, 0xF0));
    d.setFont(&fonts::Orbitron_Light_32);
    d.drawString("Vox-Cell", W / 2, 52);
    d.setTextColor(lgfx::color565(0xA8, 0xA8, 0xA8));
    d.setFont(&fonts::Roboto_Thin_24);
    d.drawString("a microcell", W / 2, 92);
    d.setFont(&fonts::Font2);
    d.drawString(version, W / 2, 120);
    constexpr int QR = 248;  // the code with its quiet zone of four modules (lgfx's margin), on white
    const int qx = (W - QR) / 2, qy = 140;
    d.fillRoundRect(qx, qy, QR, QR, 12, 0xFFFF);
    d.qrcode(URL, qx + 4, qy + 4, QR - 8, 3, true);
    d.setTextColor(lgfx::color565(0xD8, 0xD8, 0xD8));
    d.drawString("github.com/yggi/microcell", W / 2, qy + QR + 30);
    d.setTextColor(lgfx::color565(0x80, 0x80, 0x80));
    d.drawString("Touch to Close", W / 2, H - 24);
    d.endWrite();
  }

  // An item's icon: the corner's own for its index
  template <class G> void icon(G& d, rings::Corner c, int i, int x, int y, int r, uint16_t col) {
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
        switch (i - rings::VOICE_KNOBS) {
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
          case rings::Sound::About: icons::about(d, x, y, r, col); break;
        }
        break;
      default: break;
    }
  }

  // A kept scene's cells, small, in a disc
  template <class G> void thumbnail(G& d, const instrument::Scene& sc, int x, int y) {
    const int x0 = x - instrument::COLS, y0 = y - instrument::ROWS;
    for (int i = 0; i < instrument::CELLS; ++i)
      if (sc.cells[i]) {
        const int deg = (sc.cells[i] - 1) % instrument::MAX_DEGREES;
        d.fillRect(x0 + 2 * (i % instrument::COLS), y0 + 2 * (i / instrument::COLS), 2, 2,
                   colour565[deg][Inst::bandOf(i / instrument::COLS)][13]);
      }
  }

  static void task(void* arg) {
    auto& p = *static_cast<Play*>(arg);
    {
      const char* why = nullptr;
      const int64_t t0 = esp_timer_get_time();
      if (!p.engine->beginVoice(&why)) p.voiceWhy = why ? why : "the voice didn't start";
      p.voiceSetupMs = static_cast<uint32_t>((esp_timer_get_time() - t0) / 1000);
      // its tables built in PSRAM (place::keep at its most: main.cpp), the ones the field's notes read (D2 to D5, a
      // bend either side) moved into the internal RAM it can spare, the most read first
      mc::rt::place::keep = 24 * 1024;
      p.voiceWarmed = p.engine->warmVoice(36, 76, mc::rt::place::isFast);
      // from here the voice's note churn (its presses and releases' allocations) comes from the arena, not the heap: its
      // set-up's long-lived tables stayed on the heap
      if (p.arena && p.arena->ready()) mc::rt::memory::install(*p.arena, xTaskGetCurrentTaskHandle());
    }
    static float mix[BLOCK * 2];
    static int16_t pcm[BLOCK * 2];
    instrument::Target t[instrument::VOICES];
    instrument::Events e;
    int mood = -1, fixed = 0;
    uint32_t fixBlocks = 0;
    for (;;) {
      // a block: the loop's hand-offs, the engine, the samples; then the wait for I2S to take them (not the block's)
      p.sound.blockStart();
      const uint64_t controlFrom = Play::now();
      if (p.eventsFresh) {
        portENTER_CRITICAL(&p.lock);
        e = p.eventsShared;
        p.eventsFresh = false;
        portEXIT_CRITICAL(&p.lock);
        if (!fixed) p.engine->ring(e);
      }
      if (p.fresh || p.fixWanted != fixed) {
        portENTER_CRITICAL(&p.lock);
        for (int v = 0; v < instrument::VOICES; ++v) t[v] = p.shared[v];
        const int m = p.moodShared;
        p.fresh = false;
        portEXIT_CRITICAL(&p.lock);
        fixed = p.fixWanted;
        if (fixed) fixture(t, fixed);
        p.engine->set(t);
        if (m != mood) p.engine->mood(instrument::MOODS[m]), mood = m;
      }
      if (fixed && fixBlocks++ % 188 == 0) p.engine->ring(fixtureEvents(fixBlocks / 188));
      if (p.macroFresh) {
        portENTER_CRITICAL(&p.lock);
        const Engine::Macros m = p.macroShared;
        p.macroFresh = false;
        portEXIT_CRITICAL(&p.lock);
        p.engine->macros(m);
      }
      p.engine->bend(p.bendShared);
      if (p.voiceNotesWanted >= 0) p.engine->setVoiceNotes(p.voiceNotesWanted), p.voiceNotesWanted = -1;
      p.sound.record(p.secControl, static_cast<uint32_t>(Play::now() - controlFrom));
      p.engine->render(mix, BLOCK);
      {
        Engine::Meter::Scope s(p.sound, p.secPcm);
        bench::toPcm(mix, pcm, BLOCK, p.volumePct / 100.0f);
      }
      if (p.sound.blockEnd(p.out.underruns())) p.gov.window(p.sound.window());
      Engine::Meter::Scope s(p.sound, p.secWait);
      p.out.write(pcm, BLOCK);
    }
  }

  // The fixture's targets: n notes (12 at most) of D minor's pentatonic from D2 up, steady, half loud
  static void fixture(instrument::Target* t, int n) {
    static constexpr float STEPS[5] = {0, 3, 5, 7, 10};
    for (int v = 0; v < instrument::VOICES; ++v) {
      t[v] = instrument::Target{};
      if (v >= n) continue;
      t[v].note = static_cast<int8_t>(v);
      t[v].pitch = 38.0f + STEPS[v % 5] + 12.0f * static_cast<float>(v / 5);
      t[v].level = 0.5f;
      t[v].pan = v % 2 ? 0.5f : -0.5f;
    }
  }
  // and its beat: a grain and a wooden strike, at the next note each time, with four echoes as two facing walls send
  // them (room.h): the drums' load as the field's finger drums make it
  static const instrument::Events& fixtureEvents(uint32_t k) {
    static instrument::Events e;
    e = instrument::Events{};
    const float pitch = 62.0f + static_cast<float>(k % 5) * 2.0f;
    e.grain[0] = {0, pitch + 12.0f, 0.5f, 0.0f, grains::Kind::Glass};
    e.grains = 1;
    e.hit[0].body = perc::Body::Wood, e.hit[0].pitch = pitch, e.hit[0].level = 0.6f, e.hit[0].cell = 0;
    static constexpr perc::Echo ECHO[4] = {{60, 140, -90}, {120, 100, 90}, {200, 70, -60}, {320, 50, 60}};
    for (const perc::Echo& x : ECHO) e.hit[0].echo[e.hit[0].echoes++] = x;
    e.hits = 1;
    return e;
  }
};

}  // namespace voxcell::play
