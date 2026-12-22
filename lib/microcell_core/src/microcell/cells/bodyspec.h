// A resonator as the planner reads it from a piece (cells' compiler, its exciters in display.ts, its wiring in render.ts
// resonatorWiring): its body, its fundamental and its exciters, its level to the card, and what drives it.
#pragma once

#include <string>
#include <vector>

namespace mc::cells {

struct BodySpec {
  std::string name;
  std::string body;           // body=: one of the bodies (resonator.h BODIES)
  std::string board = "box";  // board=: a body, or "none"
  double freq = 440;          // its fundamental (Hz)
  double ring = 4, hard = 0.5, coupling = 0.08;
  // its exciters (its braid): each a shift in semitones from its fundamental, with what a cell it names brings
  struct Exciter {
    double shift = 0;
    std::string body;  // (its own body=, or empty)
    double ring = -1, hard = -1;  // (its own, or -1)
  };
  std::vector<Exciter> exciters;
  // its gains to the card, left and right: its level there panned as a mono sound is (render.ts panned)
  double gains[2] = {0, 0};
  // the resonators it is coupled to (couple=, from the line that says so), each at its coupling
  struct Couple {
    std::string to;
    double k = 0.02;
  };
  std::vector<Couple> couples;
  // the voices whose sound drives it (excite=), each at its gain in the mix that drives it
  struct Drive {
    std::string voice;
    double gain = 1;
  };
  std::vector<Drive> drives;
  // the read heads that drive it (excite= a mix of heads), each at its gain there
  struct Head {
    std::string tape, head;
    double gain = 1;
  };
  std::vector<Head> heads;
};

}  // namespace mc::cells
