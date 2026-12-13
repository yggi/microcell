#pragma once
// Host stand-ins for the parts of FastLED the chroma engine used, for tools/chroma_golden. CHSV here
// is not FastLED's colour conversion: both sides use the same one, which is what the check needs.
#include <cstdint>
struct CRGB { uint8_t r = 0, g = 0, b = 0; CRGB() = default; CRGB(uint8_t a, uint8_t b_, uint8_t c) : r(a), g(b_), b(c) {} };
struct CHSV { uint8_t h, s, v; CHSV(uint8_t a, uint8_t b, uint8_t c) : h(a), s(b), v(c) {} operator CRGB() const { return CRGB(h, s, v); } };
inline uint8_t lerp8by8(uint8_t a, uint8_t b, uint8_t f) { return (uint8_t)(a + ((int)(b - a) * f) / 256); }
inline CRGB& nblend(CRGB& e, const CRGB& o, uint8_t f) { e.r = lerp8by8(e.r, o.r, f); e.g = lerp8by8(e.g, o.g, f); e.b = lerp8by8(e.b, o.b, f); return e; }
