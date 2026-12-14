#pragma once
#include <cstdint>
#include "pads.h"

namespace mc {
namespace surface {

// One page of a control surface: what its pads and encoders do while it shows, how its pads
// light and what its encoders read. The surface around it (navigation, modifiers, held targets,
// feedback) hands each input to the page of the current bank, so a page knows nothing of the
// controller it runs on beyond pads and encoders. Pure.
class Page {
public:
  virtual ~Page() = default;
  // A pad pressed (velocity 1..127) or released, 0-based, rows left to right, top row first.
  virtual void press(uint8_t pad, uint8_t vel) { (void)pad; (void)vel; }
  virtual void release(uint8_t pad) { (void)pad; }
  // An encoder turned: a delta when relative, else its position 0..127.
  virtual void turn(uint8_t enc, int val, bool isRel) { (void)enc; (void)val; (void)isRel; }
  // The pads' colours (`n` of them, all off on entry).
  virtual void render(Rgb* px, uint8_t n, uint32_t nowMs) { (void)px; (void)n; (void)nowMs; }
  // What each of the 8 encoders reads now, at most 5 characters ("-" when it does nothing).
  virtual void values(char out[8][6]) const { (void)out; }
};

}  // namespace surface
}  // namespace mc
