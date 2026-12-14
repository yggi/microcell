#pragma once
// One scripted session on companion, the same on every build: a Launchkey Mini MK4 plugged in and
// played through every mode and bank (pads, encoders, buttons, Shift, keys, its own drum pads),
// the transport running with steps, Euclid lanes, p-locks, ratchets, roll and kill, a Cells loop,
// the AtomS3R button, a panic, an unplug and a replug. The rig (old.cpp, new.cpp) wires companion
// as its main.cpp does and runs its loop every millisecond; the clock ticks on time.
//
// A Rig provides: boot(), loop() (one pass of main.cpp's loop), clockPlaying(), clockUsPerTick(),
// tick() (one 24 PPQN tick, as the timer would), usb() (the Launchkey's host), cells(json),
// buttonClick(), buttonHold().
#include <Arduino.h>
#include <cstdint>
#include <microcell/midi.h>
#include "tape.h"

namespace golden {

template <typename Rig>
class Session {
public:
  explicit Session(Rig& r) : rig(r) {}

  void run() {
    rig.boot();
    ms(50);
    say("plug the Launchkey");
    rig.usb().plug(true);
    ms(400);

    say("Tracks: Sound bank, encoders on track 1");
    enc(0, 3); enc(2, -10); enc(6, -20); enc(7, 15); enc(1, 1);
    ms(400);
    say("keys on track 1, pitch bend, sustain pad");
    key(60, 100); ms(120); key(64, 90); ms(80); keyOff(60); keyOff(64); ms(50);
    lk(0, 0xE0, 0, 80); ms(20); lk(0, 0xE0, 0, 64); ms(20);
    pad(8, 100); key(67, 70); ms(150); keyOff(67); ms(50); padUp(8); ms(100);
    say("Tone bank, select track 2, presets by pad nav");
    btn(52); ms(80); enc(0, 5); enc(3, 4); enc(4, -6); ms(200);
    pad(1, 90); ms(60); padUp(1); ms(100);
    btn(107); ms(60); btn(107); ms(60); btn(106); ms(200);
    key(48, 110); ms(100); keyOff(48); ms(200);
    say("transpose pad held + key");
    pad(15, 100); key(62, 90); ms(50); keyOff(62); padUp(15); ms(200);

    say("Mixer: levels, mute tap, mute hold, solo");
    mode(0x01); ms(300);
    enc(0, -12); enc(1, 7); enc(3, -64); ms(200);
    pad(9, 100); ms(40); padUp(9); ms(200);
    pad(10, 100); ms(500); padUp(10); ms(200);
    funcDown(); pad(11, 100); ms(40); padUp(11); funcUp(); ms(200);
    funcDown(); pad(11, 100); ms(40); padUp(11); funcUp(); ms(200);
    pad(0, 100); ms(100); enc(0, 4); enc(2, 9); ms(100); padUp(0); ms(200);
    say("Mixer: L6max bank");
    btn(52); ms(100); enc(0, -5); enc(4, 12); pad(12, 100); ms(40); padUp(12); ms(300);
    ctx(true); ms(100); pad(8, 100); padUp(8); ctx(false); ms(200);

    say("FX: master encoders, FX targets, guarded track config");
    mode(0x04); ms(300);
    enc(0, 2); enc(1, 20); enc(4, -10); enc(6, -5); enc(7, -30); ms(200);
    pad(0, 100); ms(40); padUp(0); pad(3, 100); ms(40); padUp(3); ms(200);
    btn(52); ms(100);
    enc(1, 2); ms(100);
    pad(4, 100); ms(50); enc(1, 1); enc(4, 3); enc(6, 2); ms(100); padUp(4); ms(300);
    btn(51); ms(200);

    say("Sequence: steps on track 1, p-locks, ties, chord recording");
    mode(0x05); ms(300);
    pad(0, 100); padUp(0); pad(4, 100); padUp(4); pad(8, 100); padUp(8); pad(12, 100); padUp(12);
    ms(100);
    pad(4, 100); ms(50); enc(0, 5); enc(1, -20); enc(2, 10); enc(3, -30); enc(7, 2); ms(50); padUp(4);
    pad(8, 100); ms(50); key(60, 90); key(64, 90); key(67, 90); ms(50); keyOff(60); keyOff(64); keyOff(67); padUp(8);
    pad(2, 100); ms(30); pad(3, 100); padUp(3); ms(30); padUp(2);
    enc(0, 10); enc(2, 4); enc(4, 5); ms(200);
    say("context: select the drum track, kick lane, steps");
    ctx(true); ms(50); pad(3, 100); padUp(3); pad(8, 100); padUp(8); ctx(false); ms(100);
    pad(0, 100); padUp(0); pad(6, 100); padUp(6); pad(10, 100); padUp(10); ms(100);
    ctx(true); pad(9, 100); padUp(9); ctx(false);
    pad(4, 100); padUp(4); pad(12, 100); padUp(12); ms(200);

    say("play 4 bars, a ratchet, roll, kill, record a key");
    btn(115); ms(2000);
    btn(117); key(72, 100); ms(150); keyOff(72); btn(117); ms(1000);
    mode(0x04); ms(200);
    pad(12, 100); ms(600); padUp(12); ms(200);
    pad(14, 100); ms(40); padUp(14); ms(1000); pad(14, 100); ms(40); padUp(14); ms(300);
    pad(15, 100); ms(500); padUp(15); ms(500);

    say("Euclid lanes on the drum track and a melodic track");
    mode(0x05); ms(200); btn(52); ms(200);
    enc(1, 3); enc(2, 5); enc(3, 2); enc(5, -20); enc(6, 30); ms(200);
    pad(1, 100); padUp(1); pad(7, 100); padUp(7); ms(100);
    ctx(true); ctx(false); ms(200);
    pad(2, 100); padUp(2); ms(100);
    pad(3, 100); ms(50); enc(2, 3); enc(1, 4); ms(50); padUp(3); ms(100);
    funcDown(); enc(1, 2); funcUp(); ms(100);
    ctx(true); ctx(false); ms(100);
    rig.buttonClick(); ms(200);
    btn(51); ms(100);
    ctx(true); pad(0, 100); padUp(0); ctx(false); ms(100);
    btn(52); ms(100);
    pad(0, 100); padUp(0); ms(100);
    key(60, 100); key(63, 100); key(67, 100); ms(50); keyOff(60); keyOff(63); keyOff(67);
    enc(1, 4); enc(2, 3); enc(7, 2); ms(3000);

    say("a Cells loop, its bars, its mute");
    rig.cells(LOOP_JSON);
    ms(300);
    btn(52); ms(200);
    enc(1, 1); ms(1500);
    pad(9, 100); ms(800); padUp(9); ms(500);
    pad(0, 100); ms(40); padUp(0); ms(800); pad(0, 100); ms(40); padUp(0); ms(800);
    pad(1, 100); padUp(1); key(65, 100); ms(50); keyOff(65); ms(1500);

    say("Global: scale, root, quantize; drum pads of the Launchkey");
    shift(true); lk(1, 0xB6, 29, 0x02); shift(false); ms(300);
    enc(0, 2); enc(1, 3); enc(2, 1); ms(1200);
    pad(2, 100); padUp(2); ms(300);
    lk(1, 0xB6, 29, 0x01); ms(100);
    lk(0, 0x99, 36, 100); ms(50); lk(0, 0x89, 36, 0); lk(0, 0x99, 42, 80); ms(50); lk(0, 0x89, 42, 0);
    lk(1, 0xB6, 29, 0x02); ms(300);
    shift(true); lk(1, 0xB6, 29, 0x02); shift(false); ms(300);

    say("Shift + Pad nav tracks, Shift + Enc nav modes, tap Func mute, custom encoder mode");
    shift(true); btn(107); btn(107); btn(52); shift(false); ms(300);
    funcDown(); ms(30); funcUp(); ms(300); funcDown(); ms(30); funcUp(); ms(300);
    mode(0x06); ms(100); lk(0, 0xB0, 21, 40); ms(100); mode(0x02); ms(300);

    say("absolute encoders, the AtomS3R button, stop, panic");
    lk(1, 0xBF, 21, 30); lk(1, 0xBF, 21, 34); lk(1, 0xBF, 22, 90); lk(1, 0xBF, 22, 80); ms(300);
    rig.buttonClick(); ms(300);
    btn(115); ms(300);
    btn(115); ms(800);
    rig.buttonHold(); ms(400);
    shift(true); funcDown(); funcUp(); shift(false); ms(300);
    btn(115); ms(400);

    say("unplug while a key is held, replug");
    key(55, 100); ms(50);
    rig.usb().plug(false); ms(400);
    rig.usb().plug(true); ms(600);
    btn(115); ms(500);
  }

private:
  Rig& rig;

  static constexpr const char* LOOP_JSON =
      "{\"v\":1,\"name\":\"golden\",\"bpm\":126,\"ppqn\":24,\"barTicks\":96,\"loopTicks\":192,"
      "\"swap\":\"now\",\"applyBpm\":true,\"save\":false,"
      "\"init\":[[0,192,81,0],[2,193,5,0]],"
      "\"events\":[[0,0,146,48,100],[12,0,130,48,0],[24,0,146,55,90],[36,0,130,55,0],"
      "[48,2,145,60,80],[90,2,129,60,0],[96,0,146,50,100],[120,0,130,50,0],"
      "[144,3,147,64,70],[180,3,131,64,0],[150,0,178,74,30]],"
      "\"frees\":[{\"id\":\"sam.rev_lvl\",\"val\":50},"
      "{\"label\":\"Cut\",\"bus\":0,\"ch\":3,\"cc\":74,\"val\":80,\"min\":0,\"max\":127,\"midiCc\":21}]}";

  void say(const char* s) { tape().note(s); }

  // n milliseconds of companion: the loop every millisecond, clock ticks when they fall due.
  void ms(uint32_t n) {
    for (uint32_t i = 0; i < n; ++i) {
      nowUs() += 1000;
      if (rig.clockPlaying()) {
        if (!wasPlaying) nextTickUs = nowUs() - 1000 + rig.clockUsPerTick();
        while (rig.clockPlaying() && nowUs() >= nextTickUs) {
          rig.tick();
          nextTickUs += rig.clockUsPerTick();
        }
      }
      wasPlaying = rig.clockPlaying();
      rig.loop();
    }
  }

  void lk(uint8_t port, uint8_t status, uint8_t d1, uint8_t d2) {
    mc::MidiMsg m;
    m.port = port; m.status = status; m.data1 = d1; m.data2 = d2;
    rig.usb().inject(m);
    ms(2);
  }
  static uint8_t padNote(uint8_t i) { return i < 8 ? 96 + i : 112 + (i - 8); }
  void pad(uint8_t i, uint8_t v) { lk(1, 0x90, padNote(i), v); }
  void padUp(uint8_t i) { lk(1, 0x80, padNote(i), 0); }
  void enc(uint8_t i, int d) { lk(1, 0xBF, 85 + i, static_cast<uint8_t>(64 + d)); }
  void btn(uint8_t cc) { lk(1, 0xB0, cc, 127); lk(1, 0xB0, cc, 0); }
  void ctx(bool on) { lk(1, 0xB0, 104, on ? 127 : 0); }
  void funcDown() { lk(1, 0xB0, 105, 127); }
  void funcUp() { lk(1, 0xB0, 105, 0); }
  void shift(bool on) { lk(1, 0xB6, 63, on ? 127 : 0); }
  void mode(uint8_t hw) { shift(true); lk(1, 0xB6, 30, hw); shift(false); }
  void key(uint8_t n, uint8_t v) { lk(0, 0x90, n, v); }
  void keyOff(uint8_t n) { lk(0, 0x80, n, 0); }

  uint64_t nextTickUs = 0;
  bool wasPlaying = false;
};

}  // namespace golden
