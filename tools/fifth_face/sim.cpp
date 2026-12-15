// fifth's face drawn on the computer (tools/fifth_face/run.sh): face_view.h as the device runs it,
// its drawing calls printed, a made-up state (playing, track 1, a few steps, track 3 muted).
#include <fstream>
#include <sstream>
#include "face_view.h"
#include "sets_view.h"
#include "controls.h"
int main(int argc, char** argv) {
  std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
  mc::ui::Face f; std::string err;
  if (!mc::ui::readFace(ss.str(), f, err)) { fprintf(stderr, "%s\n", err.c_str()); return 1; }
  if (argc > 2 && std::string(argv[2]) == "@sets") {  // the Sets screen, with a few made-up sets
    fifth::SetsView sv;
    sv.setBounds(mc::ui::Rect{0, 64, 1280, 656});
    sv.show({"2026-12-15 0612", "2026-12-14 2310", "2026-12-14 1955 2", "2026-12-14 1955", "Night drive", "Jam with Ola"},
            "2026-12-15 0612", true, "Saved 2026-12-15 0612");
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
  const char* labels[8] = {"SAM 1","SAM 2","SAM 3","DRUMS","EXT 1","EXT 2","EXT 3","EXT 4"};
  const char* patches[8] = {"E.Piano 1","Fingered Bs","Warm Pad","Standard Kit","EXT 1","EXT 2","EXT 3","EXT 4"};
  const uint8_t programs[8] = {4, 33, 89, 0, 0, 0, 0, 0};
  for (int t = 0; t < 8; ++t) {
    auto& v = s.tracks[t];
    snprintf(v.label, sizeof(v.label), "%s", labels[t]);
    snprintf(v.patch, sizeof(v.patch), "%s", patches[t]);
    v.route = t < 4 ? 0 : 2; v.channel = t == 3 ? 10 : t + 1; v.program = programs[t];
    s.values[table.indexOfNrpn(0x100 + 0x20 * t + 2)] = programs[t];
  }
  s.tracks[2].muted = true; s.tracks[1].activity = 110; s.tracks[3].activity = 70;
  s.bpm = 120; s.beat = true; s.ports = 0b0011; s.fxOn = 0b00000101; s.fxTargets = 0b00001111;
  s.cellsLoaded = true; snprintf(s.cellsName, sizeof(s.cellsName), "night drive");
  snprintf(s.transpose, sizeof(s.transpose), "+3"); snprintf(s.lastLabel, sizeof(s.lastLabel), "Cutoff");
  snprintf(s.lastValue, sizeof(s.lastValue), "72"); s.controller = true;
  if (argc > 3) s.track = atoi(argv[3]);
  v.draw(s);
}
