#pragma once
// The same scripted session for the old and the new engine: frames at 60 Hz, hashed.
#include <cstdio>
struct Fnv { uint32_t v = 2166136261u; void add(const uint8_t* p, size_t n) { while (n--) v = (v ^ *p++) * 16777619u; } };
template <class E, class StepFn>
void session(E& e, StepFn step, const char* tag, bool rainbow) {
  if (!rainbow) e.startRainbow(0);
  Fnv all, seg;
  int frame = 0;
  auto run = [&](int frames) {
    for (int i = 0; i < frames; ++i, ++frame) {
      const uint8_t* pv; const uint8_t* ph; size_t n;
      step(1.0f / 60.0f, pv, ph, n);
      seg.add(pv, n); seg.add(ph, n); all.add(pv, n); all.add(ph, n);
    }
  };
  auto mark = [&](const char* what) { printf("%s %-14s %08x\n", tag, what, seg.v); seg = Fnv(); };
  e.demoArpOn = true; e.percBeatOn = true; run(600); mark("demo-auto");
  e.autoMode = false; e.recallScene(1, false); run(300); mark("scene1");
  e.recallScene(2, true); e.handleMidi(0xE0, 1, 0, 100); e.handleMidi(0xD0, 1, 90, 0); run(240); mark("scene2-bend");
  e.demoArpOn = false; e.percBeatOn = false;
  for (int k = 0; k < 6; ++k) { e.handleMidi(0x90, 1 + k % 3, 48 + k * 5, 70 + k * 9); run(20); }
  e.handleMidi(0xB0, 1, 64, 127); for (int k = 0; k < 6; ++k) e.handleMidi(0x80, 1 + k % 3, 48 + k * 5, 0);
  run(60); e.handleMidi(0xB0, 1, 64, 0); run(60); mark("notes-sustain");
  e.handleMidi(0xB0, 1, 1, 100); e.handleMidi(0xB0, 1, 74, 20); e.handleMidi(0xB0, 1, 75, 127); e.handleMidi(0xB0, 1, 71, 90);
  for (int k = 0; k < 5; ++k) { e.handleMidi(0x90, 10, 36 + k, 120); e.handleMidi(0x90, 4, 60 + k * 4, 100); run(15); }
  run(120); mark("cc-drums");
  e.cfg.serpentine = false; e.cfg.origin = 3; e.cfg.colorOrder = 4; e.cfg.baseGamma = 2.1f; e.rebuildXyLut();
  e.recallScene(5, false); e.demoArpOn = true; e.percBeatOn = true; e.cfg.beatPattern = 2; run(300); mark("mapping");
  e.cfg.verticalAxis = true; e.rebuildXyLut(); e.recallScene(0, false); e.autoMode = true; run(300); mark("vertical");
  e.testPatternOn = true; run(5); e.testPatternOn = false; e.clearField(); run(120); mark("test-clear");
  printf("%s %-14s %08x (%d frames)\n", tag, "ALL", all.v, frame);
}
