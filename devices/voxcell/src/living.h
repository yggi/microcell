#pragma once
#include <cmath>
#include <cstdint>

// vox-cell's living macros: the voice's five (bloom, air, glow, weight, grit, as Engine::Macros orders
// them) each your setting on the voice corner's ray, moved by the field as far as `life` lets it:
//   bloom   by the population (the share of the field alive): a full field opens up
//   air     by the living cells' mean age: old, still shapes widen the room
//   glow    by the births a generation: new life sparkles
//   weight  by the life in the lowest band: low shapes give a floor
//   grit    by the churn (births and deaths against the living): turbulence frays the sound
// Each signal is -1 to 1, followed over one breath so it swells rather than jitters, with a small swing
// in time with the breath on bloom and glow. Pure: the host calls field() each generation and update()
// each frame, and sends now[] to the engine.
namespace voxcell::living {

static constexpr int MACROS = 5;

// A generation's field, as the instrument counts it
struct Field {
  int alive = 0, born = 0, died = 0, low = 0;  // low: alive in the lowest band
  float meanAge = 0;                           // generations, of the living
};

class Macros {
public:
  float set[MACROS] = {0.4f, 0.6f, 0.3f, 0.5f, 0.1f};  // yours (the rays' ticks)
  float life = 0.35f;                                    // how far the field moves them: 0 not at all
  float now[MACROS] = {0.4f, 0.6f, 0.3f, 0.5f, 0.1f};  // what plays
  float signal[MACROS] = {};                             // the field's pull, followed

  static constexpr int SPARSE = 8;          // alive under this, the field pulls nothing
  static constexpr float DEPTH = 0.5f;      // a full signal at full life moves a macro this far
  static constexpr float SWING = 0.03f;     // the breath's swing on bloom and glow

  // A generation's field: where the signals head
  void field(const Field& f, int cells) {
    if (f.alive < SPARSE) {
      for (float& t : target) t = 0;
      return;
    }
    const float alive = static_cast<float>(f.alive);
    target[0] = clamp1((alive / static_cast<float>(cells) - 0.12f) / 0.12f);
    target[1] = clamp1((f.meanAge - 6.0f) / 10.0f);
    target[2] = clamp1((static_cast<float>(f.born) - 8.0f) / 12.0f);
    target[3] = clamp1((static_cast<float>(f.low) / alive - 0.25f) / 0.2f);
    target[4] = clamp1((static_cast<float>(f.born + f.died) / alive - 0.35f) / 0.3f);
  }

  // dtMs since the last update, a breath's length in ms, and where in it we are (0 to 1)
  void update(float dtMs, float breathMs, float breathPhase) {
    const float k = breathMs > 0 ? 1.0f - std::exp(-dtMs / breathMs) : 1.0f;
    const float swing = SWING * std::sin(6.2831853f * breathPhase);
    for (int i = 0; i < MACROS; ++i) {
      signal[i] += (target[i] - signal[i]) * k;
      const float sw = i == 0 || i == 2 ? swing * life : 0.0f;
      now[i] = clamp01(set[i] + life * DEPTH * signal[i] + sw);
    }
  }

private:
  static float clamp1(float v) { return v < -1 ? -1 : v > 1 ? 1 : v; }
  static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
  float target[MACROS] = {};
};

}  // namespace voxcell::living
