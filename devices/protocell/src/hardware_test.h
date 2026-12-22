#pragma once
// protocell's hardware test, run from the console (`test`, or `test NAME` for one check): a line a check,
//   protocell check amp pass: GAIN rests at 2412 mV, about half the amplifier's supply
// `yours` where only ears or eyes can say. It runs on a task of its own on core 0, below everything else, made at the
// start and asleep between tests: later the instruments' tables may leave no room for its stack. The device
// keeps answering; the console holds back what would read the same meter meanwhile.
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <microcell/midi.h>
#include <microcell/rt/console.h>
#include <tusb.h>

#include <atomic>

#include "audio.h"
#include "board.h"
#include "checks.h"
#include "clock.h"
#include "loader.h"
#include "planning.h"

namespace protocell {

class HardwareTest {
public:
  // What the test asks of the device: a message to the engines (the sine's while it runs), the amplifier's gain and volume as they are set (put
  // back when a check is done), the LED (null: the device's own again)
  struct Host {
    void (*send)(const mc::MidiMsg&);
    Gain (*gain)();
    float (*volume)();
    void (*led)(const uint8_t* rgb);
    uint32_t (*lost)();  // messages lost on the way to the engines, since the start
  };

  HardwareTest(mc::rt::Console& c, const Host& h) : console(c), host(h) {}

  // Once, at the start, before the instruments take the memory
  bool begin() { return xTaskCreatePinnedToCore([](void* self) { static_cast<HardwareTest*>(self)->sleep(); }, "test", 6144, this, 1, &task, 0) == pdPASS; }

  bool ready() const { return task; }
  bool running() const { return busy; }
  void stop() { stopping = true; }

  // `name` one check, or "" for them all; false when there is no such check, or a test runs
  bool start(const char* name) {
    if (running() || !task) return false;
    only = -1;
    if (name[0]) {
      for (int i = 0; i < COUNT; ++i)
        if (strcmp(CHECKS[i].name, name) == 0) only = i;
      if (only < 0) return false;
    }
    stopping = false;
    busy = true;
    xTaskNotifyGive(task);
    return true;
  }

  void list() {
    for (const Check& c : CHECKS) console.printf("check %s: %s", c.name, c.what);
  }

private:
  using Result = checks::Result;
  using Verdict = checks::Verdict;

  struct Check {
    const char* name;
    const char* what;
    Result (HardwareTest::*run)();
  };
  static constexpr int COUNT = 11;
  static const Check CHECKS[COUNT];

  mc::rt::Console& console;
  const Host host;
  std::atomic<bool> busy{false}, stopping{false};
  int only = -1;
  TaskHandle_t task = nullptr;

  void sleep() {
    for (;;) {
      ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
      run();
    }
  }

  void run() {
    int passed = 0, failed = 0, yours = 0;
    for (int i = 0; i < COUNT && !stopping; ++i) {
      if (only >= 0 && i != only) continue;
      console.printf("check %s: %s", CHECKS[i].name, CHECKS[i].what);
      const Result r = (this->*CHECKS[i].run)();
      quiet();
      if (stopping) break;
      (r.verdict == Verdict::Pass ? passed : r.verdict == Verdict::Fail ? failed : yours)++;
      console.printf("check %s %s: %s", CHECKS[i].name, checks::word(r.verdict), r.detail);
    }
    if (stopping) console.printf("test stopped");
    else console.printf("test done: %d passed, %d failed, %d yours to say", passed, failed, yours);
    busy = false;
  }

  // Waits, in steps, so `test stop` is heard; false once it is
  bool wait(uint32_t ms) {
    for (const uint32_t t0 = millis(); millis() - t0 < ms;) {
      if (stopping) return false;
      delay(5);
    }
    return !stopping;
  }
  void on(uint8_t note, uint8_t velocity = 100) { host.send(mc::MidiMsg::noteOn(1, note, velocity)); }
  void off(uint8_t note) { host.send(mc::MidiMsg::noteOff(1, note)); }
  void quiet() {
    host.send(mc::MidiMsg::cc(1, 123, 0));
    delay(250);  // the sine's release
  }

  Result memory() {
    return checks::memory(ESP.getFlashChipSize(), ESP.getPsramSize(), board::FLASH_BYTES, board::PSRAM_BYTES);
  }

  // Plugged into a computer, not only a charger
  Result usb() {
    if (!tud_mounted()) return checks::say(Verdict::Fail, "no computer has taken the USB device (a charger, or a cable without data?)");
    return checks::say(Verdict::Pass, "a computer took the USB device; its MIDI ports are \"protocell\" and \"protocell Config\"");
  }

  // GPIO 1 let go and its voltage read: the amplifier holds its GAIN pin itself
  Result amp() {
    audio::setGain(GAIN_9DB);
    delay(20);
    uint32_t sum = 0;
    for (int i = 0; i < 32; ++i) sum += analogReadMilliVolts(board::AMP_GAIN);
    audio::setGain(host.gain());  // (sets the pin's mode again: off the ADC)
    return checks::amp(sum / 32);
  }

  // The same chord at each gain, the quietest first
  Result gain() {
    audio::output.setVolume(0.5f);
    for (Gain g : {GAIN_3DB, GAIN_9DB, GAIN_12DB}) {
      audio::setGain(g);
      console.printf("  %d dB", GAIN_DB[g]);
      for (uint8_t n : {60, 64, 67}) on(n);
      const bool go = wait(1200);
      for (uint8_t n : {60, 64, 67}) off(n);
      if (!go || !wait(400)) break;
    }
    audio::output.setVolume(host.volume());
    audio::setGain(host.gain());
    return checks::say(Verdict::Yours, "three chords, each louder than the last? (3 dB is at the edge of what 3.3 V can set)");
  }

  // Five octaves up in semitones, at the volume and gain set
  Result speaker() {
    for (uint8_t n = 36; n <= 96; ++n) {
      on(n);
      const bool go = wait(90);
      off(n);
      if (!go) break;
    }
    return checks::say(Verdict::Yours, "65 Hz to 2.1 kHz in semitones: from where is it heard, and does any note rattle?");
  }

  Result loop() {
    checks::Loop l;
    Serial1.begin(31250, SERIAL_8N1, board::MIDI_RX, board::MIDI_TX);
    Serial1.setRxFIFOFull(1);  // each byte as it comes: a round trip is timed, not a batch
    delay(20);
    while (Serial1.available()) Serial1.read();
    mc::MidiStreamParser parser;
    for (l.sent = 0; l.sent < 64 && !stopping;) {
      const mc::MidiMsg m = mc::MidiMsg::noteOn(1, static_cast<uint8_t>(l.sent), static_cast<uint8_t>(1 + esp_random() % 127));
      const uint8_t bytes[3] = {m.status, m.data1, m.data2};
      const uint32_t t0 = micros();
      Serial1.write(bytes, sizeof(bytes));
      ++l.sent;
      mc::MidiMsg back;
      bool got = false;
      while (!got && micros() - t0 < 10000)
        if (Serial1.available()) got = parser.feed(static_cast<uint8_t>(Serial1.read()), back, 0);
      const uint32_t us = micros() - t0;
      if (got && back.status == m.status && back.data1 == m.data1 && back.data2 == m.data2) {
        ++l.back, l.sumUs += us;
        if (us > l.worstUs) l.worstUs = us;
      } else if (got) {
        ++l.wrong;
      }
      delay(1);
    }
    Serial1.end();
    pinMode(board::MIDI_TX, INPUT);
    pinMode(board::MIDI_RX, INPUT);
    return checks::loop(l);
  }

  Result touch() {
    checks::Pad pad[board::PAD_COUNT];
    for (uint8_t p : board::PADS) touchRead(p);  // (a pin's first read starts its channel, and may be nothing)
    console.printf("  hands off pins 7 to 13...");
    if (!wait(1000)) return Result();
    for (uint8_t i = 0; i < board::PAD_COUNT; ++i) {
      uint32_t lo = UINT32_MAX, hi = 0;
      uint64_t sum = 0;
      for (int k = 0; k < 50; ++k) {
        const uint32_t v = touchRead(board::PADS[i]);
        sum += v, lo = v < lo ? v : lo, hi = v > hi ? v : hi;
        delay(2);
      }
      pad[i].rest = static_cast<uint32_t>(sum / 50), pad[i].spread = hi - lo, pad[i].peak = 0;
    }
    console.printf("  now touch each of them in turn, 20 s");
    bool said[board::PAD_COUNT] = {};
    uint8_t felt = 0;
    for (const uint32_t t0 = millis(); millis() - t0 < 20000 && felt < board::PAD_COUNT && wait(5);)
      for (uint8_t i = 0; i < board::PAD_COUNT; ++i) {
        const uint32_t v = touchRead(board::PADS[i]);
        if (v > pad[i].peak) pad[i].peak = v;
        if (!said[i] && pad[i].touched()) said[i] = true, ++felt, console.printf("  %u felt", board::PADS[i]);
      }
    for (uint8_t i = 0; i < board::PAD_COUNT; ++i)
      console.printf("  pin %-2u at rest %6lu, wandering %lu, highest %lu (+%lu%%)", board::PADS[i], static_cast<unsigned long>(pad[i].rest),
                     static_cast<unsigned long>(pad[i].spread), static_cast<unsigned long>(pad[i].peak),
                     static_cast<unsigned long>(pad[i].risePercent()));
    return checks::touch(pad, board::PAD_COUNT);
  }

  Result led() {
    static constexpr uint8_t COLOURS[3][3] = {{40, 0, 0}, {0, 40, 0}, {0, 0, 40}};
    static const char* const NAMES[3] = {"red", "green", "blue"};
    for (int i = 0; i < 3; ++i) {
      console.printf("  %s", NAMES[i]);
      host.led(COLOURS[i]);
      if (!wait(1000)) break;
    }
    host.led(nullptr);
    return checks::say(Verdict::Yours, "red, then green, then blue?");
  }

  // A minute of eight voices, the chord changed every half second
  Result steady() {
    mc::rt::Report r;
    audio::take(r);
    audio::stage.resetStats();
    const uint32_t dropped = host.lost();
    static constexpr uint8_t ROOTS[4] = {48, 45, 41, 43}, SHAPE[8] = {0, 7, 12, 16, 19, 24, 28, 31};
    bool go = true;
    for (int beat = 0; beat < 120 && go; ++beat) {
      const uint8_t root = ROOTS[beat / 2 % 4];
      for (uint8_t s : SHAPE) on(root + s, 60);
      go = wait(500);
      for (uint8_t s : SHAPE) off(root + s);
      if (beat % 40 == 39 && beat < 119) console.printf("  %d s", (beat + 1) / 2);
    }
    checks::Steady s;
    s.answered = audio::take(r);
    s.blocks = r.blocks, s.budgetUs = r.budgetUs, s.meanUs = r.meanUs(), s.worstUs = r.block.worstUs, s.spanUs = r.spanUs;
    s.over = r.over, s.underruns = r.underruns, s.late = audio::stage.stats().late, s.dropped = host.lost() - dropped;
    return checks::steady(s, audio::RATE, audio::BLOCK);
  }

  // Its own clock with the click, a tempo no tick of which falls on a whole frame, six voices beside it
  Result clock() {
    static constexpr float BPM = 137;
    for (uint8_t n : {48, 55, 60, 64, 67, 71}) on(n, 40);
    wait(100);
    audio::stage.resetStats();
    const uint32_t dropped = host.lost();
    clock::measured = BPM;
    wait(500);
    clock::take();
    const uint64_t t0 = audio::nowUs();
    wait(10000);
    const clock::Figures f = clock::take();
    checks::Clock c;
    c.bpm = BPM, c.seconds = static_cast<double>(audio::nowUs() - t0) / 1e6;
    clock::measured = 0;
    c.ticks = f.ticks, c.least = f.least, c.late = audio::stage.stats().late, c.lost = host.lost() - dropped;
    return checks::clock(c, audio::RATE, audio::BLOCK);
  }

  // cells' step sequencer planned for eight seconds, eight voices sounding
  Result plan() {
    planning::done = planning::stop = false;
    for (const uint32_t t0 = millis(); !loader::lend(planning::run);)
      if (millis() - t0 > 10000 || !wait(20)) return checks::say(Verdict::Fail, "the loader is busy");
    for (uint8_t n : {48, 55, 60, 64, 67, 71, 74, 79}) on(n, 40);
    while (!planning::done.load(std::memory_order_acquire)) planning::stop = !wait(10), delay(planning::stop ? 10 : 0);
    return checks::plan(planning::result, PARTS);
  }
};

inline const HardwareTest::Check HardwareTest::CHECKS[HardwareTest::COUNT] = {
    {"memory", "the board's flash and PSRAM", &HardwareTest::memory},
    {"usb", "a computer on the USB-C", &HardwareTest::usb},
    {"amp", "the amplifier holds its GAIN pin", &HardwareTest::amp},
    {"gain", "a chord at 3, 9 and 12 dB", &HardwareTest::gain},
    {"speaker", "notes up the speaker's range", &HardwareTest::speaker},
    {"loop", "MIDI from 5 to 6 over the jumper", &HardwareTest::loop},
    {"led", "the LED's colours", &HardwareTest::led},
    {"steady", "a minute of eight voices with no late block", &HardwareTest::steady},
    {"clock", "ten seconds of its own clock, each tick in time", &HardwareTest::clock},
    {"plan", "cells' step sequencer planned as it would play", &HardwareTest::plan},
    {"touch", "raw touch on pins 7 to 13", &HardwareTest::touch},
};

}  // namespace protocell
