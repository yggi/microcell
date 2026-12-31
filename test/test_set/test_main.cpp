#include <cstdio>
#include <unity.h>

#include <string>

#include <microcell/brain/patch.h>
#include <microcell/brain/pattern.h>
#include <microcell/brain/set.h>

using namespace mc::brain;

void setUp() {}
void tearDown() {}

static Set sample() {
  Set s;
  s.device = "fifth";
  s.firmware = "0.0.0-next.2";
  s.name = "Night \"drive\"";
  s.saved = "2026-12-15T06:12:00";
  s.controls = {{"clock.bpm", 124}, {"clock.swing", 58}, {"t1.length", 32}, {"sam.reverb_type", 4}, {"odd", 0.25f}};
  SetStep a;
  a.index = 0;
  a.active = true;
  a.noteCount = 2;
  a.notes[0] = 36;
  a.vels[0] = 110;
  a.notes[1] = 43;
  a.vels[1] = 90;
  SetStep b;
  b.index = 31;
  b.active = true;
  b.noteCount = 1;
  b.notes[0] = 60;
  b.vels[0] = 100;
  b.pitchOff = -12;
  b.tieSteps = 3;
  b.prob = 50;
  b.cutLock = 20;
  b.ratchet = 4;
  SetStep locked;  // off, but holding a lock: kept
  locked.index = 7;
  locked.fxLock = 99;
  s.tracks[0].steps = {a, locked, b};
  SetLane l;
  l.index = 3;
  l.lane.used = true;
  l.lane.steps = 12;
  l.lane.pulses = 5;
  l.lane.rotation = 2;
  l.lane.gate = 300;
  l.lane.arp = mc::seq::Arp::UpDown;
  l.lane.noteCount = 3;
  l.lane.notes[0] = 48;
  l.lane.notes[1] = 51;
  l.lane.notes[2] = 55;
  l.lane.flips = 0x80000001u;
  s.tracks[7].lanes = {l};
  return s;
}

// Written and read back, a set is the same set, and writing that again gives the same bytes.
void test_round_trip() {
  const Set s = sample();
  const std::string text = writeSet(s);
  Set r;
  std::string err;
  TEST_ASSERT_TRUE_MESSAGE(readSet(text, r, err), err.c_str());
  TEST_ASSERT_EQUAL_STRING(text.c_str(), writeSet(r).c_str());
  TEST_ASSERT_EQUAL_STRING("Night \"drive\"", r.name.c_str());
  TEST_ASSERT_EQUAL_FLOAT(124, *r.control("clock.bpm"));
  TEST_ASSERT_EQUAL_FLOAT(0.25f, *r.control("odd"));
  TEST_ASSERT_EQUAL_INT(3, static_cast<int>(r.tracks[0].steps.size()));
  const SetStep& b = r.tracks[0].steps[2];
  TEST_ASSERT_EQUAL_INT(31, b.index);
  TEST_ASSERT_EQUAL_INT(-12, b.pitchOff);
  TEST_ASSERT_EQUAL_INT(4, b.ratchet);
  TEST_ASSERT_EQUAL_INT(99, r.tracks[0].steps[1].fxLock);
  const auto& l = r.tracks[7].lanes[0];
  TEST_ASSERT_EQUAL_INT(3, l.index);
  TEST_ASSERT_EQUAL_INT(300, l.lane.gate);
  TEST_ASSERT_EQUAL_UINT32(0x80000001u, l.lane.flips);
  TEST_ASSERT_TRUE(l.lane.arp == mc::seq::Arp::UpDown);
}

// A step lists only what differs from a new one.
void test_steps_are_short() {
  const std::string text = writeSet(sample());
  TEST_ASSERT_TRUE(text.find("{\"i\":0,\"on\":true,\"notes\":[[36,110],[43,90]]}") != std::string::npos);
  TEST_ASSERT_TRUE(text.find("{\"i\":7,\"fx\":99}") != std::string::npos);
}

// What is no set, or a set from a newer firmware, is refused; an older or sparser one loads.
void test_refuses_and_forgives() {
  Set r;
  std::string err;
  TEST_ASSERT_FALSE(readSet("{\"format\":\"something\"}", r, err));
  TEST_ASSERT_FALSE(readSet("{\"format\":\"microcell-set\",\"version\":2}", r, err));
  TEST_ASSERT_TRUE(err.find("newer") != std::string::npos);
  TEST_ASSERT_FALSE(readSet("{", r, err));
  TEST_ASSERT_TRUE(readSet("{\"format\":\"microcell-set\",\"version\":1,\"tracks\":[{\"steps\":[{\"i\":99},{\"i\":2,\"vel\":900}]}]}", r, err));
  TEST_ASSERT_EQUAL_INT(1, static_cast<int>(r.tracks[0].steps.size()));
  TEST_ASSERT_EQUAL_INT(127, r.tracks[0].steps[0].vel);  // clamped
}

void test_what_a_set_holds() {
  const mc::Control play{"clock.play", "Play", "Clock", 0, mc::CtlType::Bool, 0, 1, 0, 1, mc::CTL_NO_CC, 0, nullptr, 0, ""};
  const mc::Control panic{"play.panic", "Panic", "Clock", 0, mc::CtlType::Trigger, 0, 1, 0, 4, mc::CTL_NO_CC, 0, nullptr, 0, ""};
  const mc::Control bpm{"clock.bpm", "Tempo", "Clock", 0, mc::CtlType::Int, 40, 240, 120, 0, mc::CTL_NO_CC, 0, nullptr, 0, ""};
  TEST_ASSERT_FALSE(inSet(play));
  TEST_ASSERT_FALSE(inSet(panic));
  TEST_ASSERT_TRUE(inSet(bpm));
}

void test_file_names() {
  TEST_ASSERT_EQUAL_STRING("Night _drive_", setFileName("Night \"drive\"").c_str());
  TEST_ASSERT_EQUAL_STRING("a_b", setFileName("a/b. ").c_str());
  TEST_ASSERT_EQUAL_INT(40, static_cast<int>(setFileName(std::string(60, 'x')).size()));
}

// A pattern: written and read the same; another format refused; the presets each what they say.
void test_patterns() {
  using namespace mc::brain;
  Pattern p;
  p.name = "Night bass";
  p.length = 12;
  p.rate = 4;
  SetStep st;
  st.index = 3;
  st.active = true;
  st.noteCount = 2;
  st.notes[0] = 36, st.vels[0] = 100, st.notes[1] = 48, st.vels[1] = 90;
  st.tieSteps = 2;
  p.steps.push_back(st);
  Pattern r;
  std::string err;
  TEST_ASSERT_TRUE_MESSAGE(readPattern(writePattern(p), r, err), err.c_str());
  TEST_ASSERT_EQUAL_STRING(writePattern(p).c_str(), writePattern(r).c_str());
  TEST_ASSERT_EQUAL_INT(12, r.length);
  TEST_ASSERT_EQUAL_INT(2, r.steps[0].tieSteps);
  TEST_ASSERT_FALSE(readPattern("{\"format\":\"microcell-set\",\"version\":1}", r, err));
  const auto presets = presetPatterns();
  TEST_ASSERT_EQUAL_INT(5, static_cast<int>(presets.size()));
  TEST_ASSERT_TRUE(presets[0].drums);  // four on the floor: the kick on every beat
  int kicks = 0;
  for (const auto& s : presets[0].steps)
    for (uint8_t n = 0; n < s.noteCount; ++n) kicks += s.notes[n] == 36;
  TEST_ASSERT_EQUAL_INT(4, kicks);
  TEST_ASSERT_EQUAL_INT(3, presets[2].steps[0].noteCount);  // the chord pad's chords
  TEST_ASSERT_EQUAL_INT(16, presets[3].playing());          // the arpeggio on every step
  for (const auto& q : presets) {
    TEST_ASSERT_TRUE(q.playing() > 0);
    for (const auto& s : q.steps) TEST_ASSERT_TRUE(s.index < q.length && s.index + s.tieSteps <= q.length);
  }
}

// A patch: written and read the same; what it leaves unsaid is its built-in's default; what is no
// patch, or for something this firmware doesn't know, refused.
void test_patches() {
  Patch p = defaultPatch(38, false);
  p.name = "Dub \"bass\"";
  p.values[4] = 41;  // cutoff
  Patch r;
  std::string err;
  TEST_ASSERT_TRUE_MESSAGE(readPatch(writePatch(p), r, err), err.c_str());
  TEST_ASSERT_EQUAL_STRING(writePatch(p).c_str(), writePatch(r).c_str());
  TEST_ASSERT_EQUAL_STRING(p.name.c_str(), r.name.c_str());
  TEST_ASSERT_TRUE(writePatch(p).find("macro") == std::string::npos);

  TEST_ASSERT_TRUE(readPatch("{\"format\":\"microcell-patch\",\"version\":1,\"for\":\"sam2695\","
                             "\"set\":{\"program\":89,\"cutoff\":300,\"macro1\":3,\"volume\":9}}", r, err));
  TEST_ASSERT_EQUAL(89, r.program());
  TEST_ASSERT_EQUAL(127, r.values[4]);
  TEST_ASSERT_EQUAL(72, r.values[PATCH_REVERB]);  // a pad's
  TEST_ASSERT_EQUAL(Patch::UNSAID, r.values[13]);

  // a kit the ROM lacks is the standard one; external gear keeps what a patch leaves unsaid
  TEST_ASSERT_TRUE(readPatch("{\"format\":\"microcell-patch\",\"version\":1,\"for\":\"sam2695-drums\",\"set\":{\"program\":7}}", r, err));
  TEST_ASSERT_EQUAL(0, r.program());
  TEST_ASSERT_TRUE(readPatch("{\"format\":\"microcell-patch\",\"version\":1,\"for\":\"external\",\"set\":{\"macro1\":3}}", r, err));
  TEST_ASSERT_EQUAL(3, r.values[13]);
  TEST_ASSERT_EQUAL(Patch::UNSAID, r.values[PATCH_PROGRAM]);

  // a cells patch: its instrument and its knobs by place, nothing a cells instrument lacks; the chip's tone, no knobs
  TEST_ASSERT_TRUE(readPatch("{\"format\":\"microcell-patch\",\"version\":1,\"name\":\"Glass\",\"for\":\"cells\",\"instrument\":\"electric_piano\","
                             "\"set\":{\"program\":14,\"k1\":80,\"k8\":3,\"cutoff\":9}}", r, err));
  TEST_ASSERT_EQUAL_STRING("electric_piano", r.instrument.c_str());
  TEST_ASSERT_EQUAL(14, r.program());
  TEST_ASSERT_EQUAL(Patch::UNSAID, r.values[4]);  // (no cutoff)
  TEST_ASSERT_EQUAL(Patch::UNSAID, r.values[PATCH_PARAM_COUNT - 7]);  // (k2: as the instrument writes it)
  TEST_ASSERT_EQUAL(3, r.values[PATCH_PARAM_COUNT - 1]);
  TEST_ASSERT_EQUAL_STRING("{\"format\":\"microcell-patch\",\"version\":1,\"name\":\"Glass\",\"for\":\"cells\",\"instrument\":\"electric_piano\",\n"
                           "\"set\":{\"program\":14,\"k1\":80,\"k8\":3}}\n", writePatch(r).c_str());
  TEST_ASSERT_TRUE(readPatch("{\"format\":\"microcell-patch\",\"version\":1,\"for\":\"chip\",\"set\":{\"program\":3,\"cutoff\":90,\"k1\":5}}", r, err));
  TEST_ASSERT_EQUAL(90, r.values[4]);
  TEST_ASSERT_EQUAL(Patch::UNSAID, r.values[PATCH_PARAM_COUNT - 8]);
  TEST_ASSERT_TRUE(r.instrument.empty());

  for (const char* no : {"{", "{\"format\":\"microcell-set\",\"version\":1}",
                         "{\"format\":\"microcell-patch\",\"version\":2,\"for\":\"sam2695\",\"set\":{\"program\":1}}",
                         "{\"format\":\"microcell-patch\",\"version\":1,\"for\":\"theremin\",\"set\":{\"program\":1}}",
                         "{\"format\":\"microcell-patch\",\"version\":1,\"for\":\"sam2695\",\"set\":{\"cutoff\":1}}"})
    TEST_ASSERT_FALSE_MESSAGE(readPatch(no, r, err), no);
}

// patches.txt beside it: one patch of each kind, as fifth writes them, which cell-universe's translation to layers is held
// to (fixtures/microcell/patches.txt there): each read and written again is the same bytes.
void test_the_shared_patches() {
  const std::string path = std::string(__FILE__).substr(0, std::string(__FILE__).rfind('/') + 1) + "patches.txt";
  FILE* f = std::fopen(path.c_str(), "rb");
  TEST_ASSERT_NOT_NULL_MESSAGE(f, path.c_str());
  std::string all;
  char buf[512];
  for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) all.append(buf, n);
  std::fclose(f);
  int kinds = 0;
  for (size_t at = 0; at < all.size();) {
    const size_t end = all.find("---\n", at);
    const std::string one = all.substr(at, end == std::string::npos ? std::string::npos : end - at);
    at = end == std::string::npos ? all.size() : end + 4;
    Patch p;
    std::string err;
    TEST_ASSERT_TRUE_MESSAGE(readPatch(one, p, err), err.c_str());
    TEST_ASSERT_EQUAL_STRING(one.c_str(), writePatch(p).c_str());
    kinds |= 1 << static_cast<int>(p.what);
  }
  TEST_ASSERT_EQUAL((1 << static_cast<int>(PatchFor::COUNT)) - 1, kinds);  // one of each
}

// Every built-in has a default, whole and in range, its tone the ROM's own.
void test_default_patches() {
  for (int prog = 0; prog < 128; ++prog)
    for (bool drums : {false, true}) {
      const Patch d = defaultPatch(static_cast<uint8_t>(prog), drums);
      TEST_ASSERT_FALSE(d.name.empty());
      for (uint8_t i = 0; i < PATCH_PARAM_COUNT; ++i) {
        if (!patchHolds(d.what, i)) {
          TEST_ASSERT_EQUAL(Patch::UNSAID, d.values[i]);
          continue;
        }
        TEST_ASSERT_TRUE(d.values[i] >= 0 && d.values[i] <= 127);
        if (i > PATCH_CHORUS) TEST_ASSERT_EQUAL(PATCH_PARAMS[i].neutral, d.values[i]);
      }
    }
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_round_trip);
  RUN_TEST(test_steps_are_short);
  RUN_TEST(test_refuses_and_forgives);
  RUN_TEST(test_what_a_set_holds);
  RUN_TEST(test_file_names);
  RUN_TEST(test_patterns);
  RUN_TEST(test_patches);
  RUN_TEST(test_the_shared_patches);
  RUN_TEST(test_default_patches);
  return UNITY_END();
}
