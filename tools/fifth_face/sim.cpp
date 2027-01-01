// fifth's face drawn on the computer (tools/fifth_face/run.sh): face_view.h as the device runs it,
// its drawing calls printed, a made-up state (playing, track 1, a few steps, track 3 muted).
#include <cstdlib>
#include <fstream>
#include <sstream>
#include "face_view.h"
#include "header_view.h"
#include "library_view.h"
#include "settings_view.h"
#include "controls.h"
#include "cells/instruments.h"
int main(int argc, char** argv) {
  std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
  mc::ui::Face f; std::string err;
  if (!mc::ui::readFace(ss.str(), f, err)) { fprintf(stderr, "%s\n", err.c_str()); return 1; }
  // fifth's own screens, with made-up contents: the Library (@songs, @scenes, @patterns, @instruments, @touchpresets), @load (its question), @name (the
  // keyboard), @settings
  const std::string own = argc > 2 ? argv[2] : "";
  const mc::ui::Rect below{0, 64, 1280, 656};
  auto madeUp = []() {
    mc::brain::Song s;
    s.saved = "2026-12-31T22:41:00";
    s.firmware = "0.0.0-next.21";
    s.controls = {{"clock.bpm", 104}, {"clock.swing", 58}, {"keys.root", 45}, {"keys.scale", 2}, {"t1.program", 4},
                  {"t2.program", 33}, {"t3.program", 89}, {"t4.channel", 10}, {"t4.program", 16}, {"t5.route", 5}, {"t6.route", 2}};
    s.instruments = {{"t5", "sympathy"}};
    s.tracks = {"t1", "t2", "t3", "t4", "t5"};
    const int bars[] = {4, 8, 8, 4, 1};
    for (int i = 0; i < 5; ++i) {
      mc::brain::SongScene one;
      one.id = "scene-" + std::to_string(i + 1), one.bars = static_cast<uint8_t>(bars[i]);
      for (uint8_t t = 0; t < 5; ++t) one.play.push_back({t, static_cast<uint16_t>(t * 8 + i % (1 + t)), 0});
      s.scenes.push_back(one);
      s.order.push_back({static_cast<uint16_t>(i), static_cast<uint8_t>(1 + i % 2)});
    }
    return s;
  };
  auto header = [](bool library, bool settings) {
    fifth::header::draw(M5.Display, {"LK4 49 MK4", true, FIFTH_VERSION, "Night drive", true, library, settings});
  };
  // the Library, a tab each, its question before a song is replaced
  static const char* const TABS[] = {"@songs", "@scenes", "@patterns", "@instruments", "@touchpresets"};
  int tab = own == "@load" ? 0 : -1;
  for (int i = 0; i < 5; ++i)
    if (own == TABS[i]) tab = i;
  if (tab >= 0) {
    namespace lib = fifth::library;
    using Key = lib::Key;
    lib::View v;
    v.setBounds(below);
    v.tabs({"Songs", "Scenes", "Patterns", "Instruments", "Touch"});
    lib::Details d;
    auto keys = [&](const char* fresh, const char* load, bool back, const char* save, bool over, bool asNew) {
      v.key(Key::New, fresh, true), v.key(Key::Load, load, true), v.key(Key::PutBack, "Put back", back);
      v.key(Key::SaveOver, "Save over it", over), v.key(Key::SaveNew, save, asNew);
    };
    if (tab == 0) {
      v.show(0, {{"Night drive", "playing"}, {"Jam with Ola"}, {"2026-12-31 0612"}, {"Winter", "set", false}, {"2026-12-14 2310", "set", false}}, "Playing: Night drive, changed since");
      v.choose("Jam with Ola");
      d.lines = lib::describeSong(madeUp());
      keys("New song", "Load", false, "Save as new", true, true);
    } else if (tab == 1) {
      v.show(1, {{"break"}, {"chorus"}, {"verse"}, {"wide pad"}}, "Playing: scene-3, 4 bars, of Night drive");
      v.choose("chorus");
      mc::brain::SongData s;
      s.song = madeUp();
      const char* names[] = {"kick", "bass-2", "pad", "hats", "bells"};
      s.song.tracks = {"t4", "t2", "t3", "t1", "t5"};
      s.song.scenes[0].play.clear();
      for (uint8_t i = 0; i < 5; ++i) {
        s.song.clips.push_back({names[i], i == 4 ? "notes" : "steps"});
        s.clips.emplace_back();
        if (i < 4) s.clips.back().grid = std::make_unique<mc::brain::Grid>(), s.clips.back().grid->length = i == 1 ? 32 : 16, s.clips.back().grid->lanes[0].used = i == 3;
        else s.clips.back().notes.notes.resize(23);
        s.song.scenes[0].play.push_back({i, i, i});
      }
      d.lines = lib::describeScene(s);
      v.say("Loaded chorus: it starts at the end of verse");
      keys("New scene", "Load", true, "Save as new", true, true);
    } else if (tab == 2) {
      v.show(2, {{"Four on the floor", "preset", false}, {"Bassline", "preset", false}, {"Chord pad", "preset", false}, {"Arpeggio", "preset", false}, {"Melody", "preset", false}, {"Night bass"}, {"Ola's hats"}}, "T1 SAM 1: 7 steps");
      d.steps = mc::brain::presetPatterns()[0];
      d.lines = {lib::describePattern(*d.steps)};
      keys("New pattern", "Load into T1", false, "Save as new", false, true);
    } else if (tab == 3) {
      v.show(3, {{"Synth Bass 1", "default", false}, {"Acid"}, {"Dub bass", "loaded"}, {"Night pad"}, {"Wide keys"}}, "T1 SAM 1: 038 Synth Bass 1");
      v.choose("Dub bass");
      auto p = mc::brain::defaultPatch(38, false);
      const int to[] = {0, 38, 20, 0, 41, 82, 64, 50, 78, 18};
      for (uint8_t i = 0; i < 10; ++i) p.values[i] = to[i];
      d.sound = p;
      d.lines = {lib::instrumentOf(p)};
      v.say("Loaded Dub bass");
      keys("New", "Load into T1", true, "Save as new", true, true);
    } else {
      v.show(4, {{"Notes", "1"}, {"Chords", "2"}, {"Filter", "3"}, {"Bass", "4"}, {"Sends", "5"}, {"Mix", "6"}, {"Drums", "7"}}, "Set now: cutoff across, resonance up");
      v.choose("Filter");
      d.lines = {"Across|cutoff", "Up|resonance", "Reach|this track", "Motion|2 bars"};
      keys("Built-in back", "Load", false, "", true, false);
    }
    v.details(d);
    header(true, false);
    v.draw(M5.Display);
    if (own == "@load") {
      fifth::ui::Dialog q;
      q.setBounds(below);
      q.ask("Save the song playing first?", {"Night drive has changes that are not saved.", "Loading Jam with Ola replaces it."}, {"Save it first", "Load without", "Cancel"});
      q.draw(M5.Display);
    }
    return 0;
  }
  if (own == "@name") {
    fifth::ui::TextEntry e;
    e.setBounds(below);
    e.begin("A name for the song playing", "2026-12-16 0712");
    e.draw(M5.Display);
    return 0;
  }
  if (own == "@settings") {
    fifth::SettingsView sv;
    sv.setBounds(below);
    sv.show(true, {"fifth 0.0.0-next.16", "Controller (USB-A): Launchkey MK4 37", "Computer (USB-C): connected", "Card: SDMMC 4-bit 40 MHz"});
    sv.draw(M5.Display);
    return 0;
  }
  static mc::ControlTable table(fifth::FIFTH);
  fifth::FaceView v(table, f);
  v.setBounds(mc::ui::Rect{0, 64, 1280, 656});
  if (argc > 2) v.choose(argv[2]);
  fifth::FaceState s;
  for (uint16_t i = 0; i < table.size(); ++i) s.values[i] = table.at(i).def;
  s.values[table.indexOfNrpn(1)] = 1; s.playing = true; s.curStep = 5; s.steps = 0x9191; s.track = 0;
  s.values[table.indexOfNrpn(0x100 + 0x20 * 2 + 13)] = 1;
  const char* labels[8] = {"SAM 1","SAM 2","SAM 3","DRUMS","EXT 1","EXT 2","EXT 3","CELLS 1"};
  const char* patches[8] = {"E.Piano 1","Fingered Bs","Warm Pad","Standard Kit","EXT 1","EXT 2","EXT 3","electric_piano"};
  const uint8_t programs[8] = {4, 33, 89, 0, 0, 0, 0, 14};
  for (int t = 0; t < 8; ++t) {
    auto& v = s.tracks[t];
    snprintf(v.label, sizeof(v.label), "%s", labels[t]);
    snprintf(v.patch, sizeof(v.patch), "%s", patches[t]);
    v.route = t < 4 ? 0 : t < 7 ? 2 : 5; v.channel = t == 3 ? 10 : t + 1; v.program = programs[t];
    s.values[table.indexOfNrpn(0x100 + 0x20 * t + 2)] = programs[t];
    s.values[table.indexOfNrpn(0x100 + 0x20 * t)] = v.route;
  }
  s.tracks[2].muted = true; s.tracks[1].activity = 110; s.tracks[3].activity = 70;
  s.bpm = 120; s.beat = true; s.ports = 0b0011; s.fxOn = 0b00000101; s.fxTargets = 0b00001111;
  s.cellsLoaded = true; snprintf(s.cellsName, sizeof(s.cellsName), "night drive");
  snprintf(s.transpose, sizeof(s.transpose), "+3"); snprintf(s.lastLabel, sizeof(s.lastLabel), "Cutoff");
  snprintf(s.lastValue, sizeof(s.lastValue), "72"); s.controller = true;
  if (argc > 3) s.track = atoi(argv[3]);
  // the Sound page's picker: the built-in cells instruments, a few on the card; track 7 a chip's (a 4th argument of 6)
  s.cellsNames = fifth::cells::instruments::NAMES, s.cellsCount = fifth::cells::instruments::COUNT;
  snprintf(s.cardNames[0], sizeof(s.cardNames[0]), "sympathy"), snprintf(s.cardNames[1], sizeof(s.cardNames[1]), "night_drive");
  snprintf(s.cardNames[5], sizeof(s.cardNames[5]), "glass_harp");
  if (argc > 4 && atoi(argv[4]) == 6) {
    auto& v = s.tracks[6];
    v.route = 6, v.program = 5, snprintf(v.label, sizeof(v.label), "CHIP 1"), snprintf(v.patch, sizeof(v.patch), "SID Sync Lead");
    s.values[table.indexOfNrpn(0x100 + 0x20 * 6)] = 6, s.values[table.indexOfNrpn(0x100 + 0x20 * 6 + 2)] = 5;
  }
  if (s.tracks[s.track].route == 5) {  // a cells instrument's knobs, by its names, some turned
    const char* knobs[8] = {"brightness", "bark", "tine", "release", "tremolo", "rate", "drive", "room"};
    for (int k = 0; k < 8; ++k) snprintf(s.knobNames[k], sizeof(s.knobNames[k]), "%s", knobs[k]);
    const int at[8] = {80, 40, 64, 30, 0, 70, 20, 50};
    for (int k = 0; k < 8; ++k) s.values[table.indexOfNrpn(static_cast<uint16_t>(0x200 + 0x20 * s.track + k))] = at[k];
  }
  // the pattern in detail: a few steps, one with locks, a tie, step 5 chosen; a drum track's kick lane
  s.drums = s.track == 3;
  for (int i = 0; i < 32; ++i) {
    auto& sv = s.stepViews[i];
    if (!((s.steps >> i) & 1u)) continue;
    sv.flags = fifth::StepView::ACTIVE; sv.vel = static_cast<uint8_t>(60 + (i * 37) % 67);
    if (s.drums) sv.flags |= i % 4 == 0 ? fifth::StepView::LANE : fifth::StepView::GHOST;
  }
  s.stepViews[4].flags = fifth::StepView::ACTIVE | fifth::StepView::LOCKS; s.stepViews[4].tie = 2; s.stepViews[5].flags = fifth::StepView::TIE;
  // step 5 being edited when FIFTH_STEP says so: "held" (a finger on it), "details" (let go), "off" (its details,
  // the step switched off)
  const char* stepMode = std::getenv("FIFTH_STEP");
  s.step = stepMode ? 4 : 0xFF;
  s.stepHeld = stepMode && std::string(stepMode) == "held";
  s.stepLeft = 7;
  snprintf(s.stepNote, sizeof(s.stepNote), s.drums ? "Step 5  Kick 1 on" : "Step 5  E4 +2");
  const char* encs[fifth::ENC_BANKS][8] = {{"120", "54%", "16", "1/16", "50%", "<->", "75%", "+0"},
                                           {"3", "16", "5", "2", "50%", "100%", "0", "Chord"},
                                           {"3", "100%", "+20", "16", "100", "50%", "100%", "1/8"},
                                           {"5/24", "2", "", "", "", "", "", ""},
                                           {"+7", "96", "2st", "80%", "Off", "Off", "64", "2x"},
                                           {"1/16", "", "", "", "", "", "", ""}};
  for (int b = 0; b < fifth::ENC_BANKS; ++b)
    for (int e = 0; e < 8; ++e) snprintf(s.enc[b][e], 6, "%s", encs[b][e]);
  s.laneCount = s.drums ? 16 : 8; s.lane = 2;
  for (int l = 0; l < s.laneCount; ++l) {
    auto& lv = s.lanes[l];
    if (s.drums) snprintf(lv.name, sizeof(lv.name), "%s", l == 8 ? "Kick 1" : l == 10 ? "Snare 1" : l == 12 ? "CH Hat" : "Perc");
    else snprintf(lv.name, sizeof(lv.name), l == 2 ? "L3 E4+1" : "Lane %d", l + 1);
    lv.pulses = static_cast<uint8_t>(l < 4 ? 3 + l : 0); lv.len = 16; lv.live = l < 4; lv.muted = l == 1;
  }
  // melodic steps' notes and gates; a tie over steps 13 and 14; the tracks' patterns; keys the controller holds
  if (s.drums) {
    for (int i = 0; i < 32; ++i) {
      auto& sv = s.stepViews[i];
      if (!(sv.flags & fifth::StepView::ACTIVE)) continue;
      sv.chord = 0;
      sv.chordNotes[sv.chord++] = 42;
      if (i % 4 == 0) sv.chordNotes[sv.chord++] = 36;
      if (i % 8 == 4) sv.chordNotes[sv.chord++] = 38;
    }
  }
  if (!s.drums) {
    for (int i = 0; i < 32; ++i) {
      auto& sv = s.stepViews[i];
      if (!(sv.flags & fifth::StepView::ACTIVE)) continue;
      sv.note = static_cast<uint8_t>(48 + (i * 5) % 14); sv.notes = i == 8 ? 3 : i == 4 ? 2 : 1; sv.gate = static_cast<uint8_t>(40 + (i * 13) % 61);
      // a chord on 9 (a triad), a fifth on 5
      sv.chord = sv.notes;
      for (int k = 0; k < sv.notes; ++k) sv.chordNotes[k] = static_cast<uint8_t>(sv.note + (k == 0 ? 0 : i == 4 ? 7 : k * 4 - (k == 2)));
    }
    s.stepViews[12].tie = 3; s.stepViews[13].flags = fifth::StepView::TIE; s.stepViews[14].flags = fifth::StepView::TIE;
    s.stepViews[15].flags &= ~fifth::StepView::ACTIVE;
  }
  if (stepMode && std::string(stepMode) == "off") {
    s.stepViews[4].flags = 0;
    if (!s.drums) s.stepViews[5].flags = 0;
  }
  for (int t = 0; t < 8; ++t) { s.tracks[t].hasSteps = t < 4; s.tracks[t].hasLanes = t == 1 || t == 3; }
  s.tracks[5].solo = true;
  for (int k : {36, 42}) s.keysHeld[k >> 5] |= 1u << (k & 31);
  s.laneLen = 16; s.lanePos = 6; s.laneHits = 0x4925; s.laneFlips = 0x0100;
  s.cellsBars = 24; s.cellsBar = 4; s.cellsWindow = 2; s.cellsWindowStart = 4;
  // the Touch page: a preset by its number (FIFTH_PRESET), "held" after it when Hold keeps a value and a note;
  // FIFTH_WAYS "x,y" two axes by number instead; FIFTH_MOTION a motion going round
  namespace mb = mc::brain;
  auto put = [&](uint16_t n, float v) { s.values[table.indexOfNrpn(n)] = v; };
  for (int i = 0; i < mb::TOUCH_PRESET_COUNT; ++i) {
    snprintf(s.pad.presets[i], sizeof(s.pad.presets[i]), "%s", mb::TOUCH_DEFAULTS[i].name);
    s.pad.ways[i][0] = mb::TOUCH_DEFAULTS[i].values[0], s.pad.ways[i][1] = mb::TOUCH_DEFAULTS[i].values[1];
  }
  s.pad.home[0] = s.pad.home[1] = 64, s.pad.channel = 2;
  if (const char* preset = std::getenv("FIFTH_PRESET")) {
    const int k = (atoi(preset) + mb::TOUCH_PRESET_COUNT - 1) % mb::TOUCH_PRESET_COUNT;
    put(mb::N_TOUCH_PRESET, k + 1);
    for (int i = 0; i < mb::TOUCH_FIELD_COUNT; ++i) put(mb::TOUCH_PRESET_FIELDS[i], mb::TOUCH_DEFAULTS[k].values[i]);
    if (std::strstr(preset, "held")) put(mb::N_TOUCH_HOLD, 1), s.pad.on = true, s.pad.at[0] = 100, s.pad.at[1] = 30, s.pad.held[0][0] = 100, s.pad.held[0][1] = 30;
  }
  if (const char* ways = std::getenv("FIFTH_WAYS")) {
    int x = 0, y = 0;
    std::sscanf(ways, "%d,%d", &x, &y);
    put(mb::N_TOUCH_X, x), put(mb::N_TOUCH_Y, y), s.pad.changed = true;
  }
  if (std::getenv("FIFTH_MOTION")) {
    put(mb::N_TOUCH_MOTION, 1);
    s.pad.pathN = 96;
    for (int i = 0; i < 96; ++i) {
      const float a = i * 6.2832f / 80;
      s.pad.path[i][0] = i < 80 ? static_cast<uint8_t>(72 + 42 * std::cos(a)) : 0xFF;
      s.pad.path[i][1] = i < 80 ? static_cast<uint8_t>(66 + 44 * std::sin(a)) : 0xFF;
    }
    s.pad.on = true, s.pad.at[0] = s.pad.path[24][0], s.pad.at[1] = s.pad.path[24][1];
  }
  // a song in its verse, the chorus next (FIFTH_SONG: "none", or "long" for more than a page of it)
  const std::string song = std::getenv("FIFTH_SONG") ? std::getenv("FIFTH_SONG") : "";
  if (song != "none") {
    auto& g = s.song;
    const struct { const char* name; int bars, tracks; } scenes[] = {{"Intro", 4, 0b1010}, {"Verse", 4, 0b1011}, {"Chorus", 4, 0b10011111}, {"Break", 4, 0b0110}, {"Outro", 4, 0b0010}, {"End", 1, 0b0010}};
    g.on = true, g.scenes = 6;
    for (int i = 0; i < 6; ++i) snprintf(g.scene[i].name, 16, "%s", scenes[i].name), g.scene[i].bars = scenes[i].bars, g.scene[i].tracks = scenes[i].tracks;
    const int order[][2] = {{0, 1}, {1, 2}, {2, 2}, {3, 1}, {2, 2}, {4, 1}, {5, 1}};
    for (auto& o : order) g.order[g.entries++] = {static_cast<uint8_t>(o[0]), static_cast<uint8_t>(o[1])};
    if (song == "long") {
      for (; g.scenes < 14; ++g.scenes) snprintf(g.scene[g.scenes].name, 16, "Scene %d", g.scenes + 1), g.scene[g.scenes].bars = 8, g.scene[g.scenes].tracks = 0x5A;
      for (int i = 0; i < 30; ++i) g.order[g.entries++] = {static_cast<uint8_t>(i % 14), static_cast<uint8_t>(1 + i % 3)};
    }
    g.canCut = true;
    g.entry = 1, g.time = 1, g.bar = 2, g.next = 2, g.songBar = 10, g.songBars = 37;
    for (int i = g.entries - 1; i >= 0; --i) g.scene[g.order[i].scene].entry = static_cast<uint16_t>(i);
    const char* clips[8] = {"Keys 1", "Bass 1", "", "Beat 1", "", "", "", "Tune"};
    for (int t = 0; t < 8; ++t) {
      snprintf(g.clip[t].name, 16, "%s", clips[t]), g.clip[t].at = 90;
      g.clip[t].of = t < 4 ? 2 : clips[t][0] ? 1 : 0, g.clip[t].which = clips[t][0] ? 1 : 0, g.clip[t].scenes = clips[t][0] ? 3 : 0;
      for (int c = 0; c < 32 && clips[t][0]; ++c)
        g.clip[t].columns[c] = t == 0 ? 0b10010001 << (c / 8 % 3) : t == 1 ? (c % 4 < 3 ? 1 << (3 + c / 4 * 5 % 7) : 0) : t == 3 ? (c % 4 == 0 ? 1 << (c % 8 ? 9 : 1) : 0) | (c % 2 ? 0 : 1 << 6) : 1 << (c * 7 / 3 % 12);
    }
  }
  if (song == "aside") s.song.entry = s.song.next = 0x8000 | 3, s.song.scenes = 7, snprintf(s.song.scene[6].name, 16, "Scene 1"), s.song.scene[6].bars = 4, s.song.entry = s.song.next = 0x8000 | 6, s.song.scene[6].tracks = 5, s.song.scene[6].entry = 0xFFFF, s.song.clip[1].joins = true;
  v.draw(s);
  // a finger: "x,y" held, or "x,y,tx,ty" dragged to (tx, ty); the face drawn again over the first
  if (argc > 4) {
    int x = 0, y = 0, tx = -1, ty = -1;
    std::sscanf(argv[4], "%d,%d,%d,%d", &x, &y, &tx, &ty);
    if (v.onPad(x, y)) {  // the touch surface: a finger at each point given, their notes sounding
      for (int k = 0; k < (tx < 0 ? 1 : 2); ++k)
        if (v.touchKey(k, k ? tx : x, k ? ty : y, true, false, s) && v.action(0).kind == fifth::FaceAction::Kind::Touch) {
          auto u8 = [&](uint16_t n) { return static_cast<uint8_t>(s.values[table.indexOfNrpn(n)]); };
          const mb::TouchMap m(static_cast<mb::TouchAxis>(u8(mb::N_TOUCH_X)), static_cast<mb::TouchAxis>(u8(mb::N_TOUCH_Y)), s.drums, u8(mb::N_TOUCH_OCTAVE), u8(mb::N_TOUCH_RANGE), u8(mb::N_TOUCH_CHORDS), u8(mb::N_ROOT), static_cast<mc::ScaleType>(u8(mb::N_SCALE)));
          uint8_t notes[mc::keys::CHORD_NOTES];
          const uint8_t n = m.at(v.action(0).index >> 7 & 0x7F, v.action(0).index & 0x7F, notes);
          for (uint8_t i = 0; i < n; ++i) s.keysHeld[notes[i] >> 5] |= 1u << (notes[i] & 31);
        }
      v.draw(s);
      return 0;
    }
    v.touch(x, y, true, false, s);
    for (int t = 1; t <= 20; ++t) {
      stubMillis += 16;
      const int px = tx < 0 ? x : x + (tx - x) * t / 20, py = ty < 0 ? y : y + (ty - y) * t / 20;
      const int n = v.touch(px, py, false, false, s);
      for (int i = 0; i < n; ++i)
        if (v.action(i).kind == fifth::FaceAction::Kind::Set) s.values[v.action(i).index] = v.action(i).value;
    }
    v.draw(s);
  }
}
