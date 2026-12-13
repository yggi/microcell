// The engine as it was in devices/chromafield/src/engine.h (copied in by run.sh from a commit).
#include "old_engine.h"
#include "session.h"
static ChromaFieldEngine e;
static CRGB leds[NUM_LEDS];
int main(int argc, char**) {
  e.init();
  session(e, [&](float dt, const uint8_t*& pv, const uint8_t*& ph, size_t& n) {
    e.step(dt, leds); pv = e.previewRgb; ph = reinterpret_cast<uint8_t*>(leds); n = NUM_LEDS * 3; }, "frames", argc > 1);
}
