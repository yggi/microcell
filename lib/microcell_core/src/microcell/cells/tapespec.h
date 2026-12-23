// A sound tape as the planner reads it from a piece (cells' compiler, AudioTape and its wiring in render.ts
// resonatorWiring): its settings and heads, the voices that record onto it, and its heads back to the card.
#pragma once

#include <string>
#include <vector>

namespace mc::cells {

struct TapeSpec {
  std::string name;
  double length = 0, erase = 1, tone = 7000, drive = 0.15, hiss = 0, print = 0, printgap = 0.6, dropout = 0;
  struct Head {
    std::string name;
    double at = 0, wander = 0, wanderhz = 0.2;
  };
  std::vector<Head> heads;
  // the voices of the mix written (write=) that record onto it, each at its gain in that mix
  struct Record {
    std::string voice;
    double gain = 1;
  };
  std::vector<Record> records;
  // its heads back to the card, each at its gains left and right
  struct Return {
    std::string head;
    double gains[2] = {0, 0};
  };
  std::vector<Return> returns;
};

}  // namespace mc::cells
