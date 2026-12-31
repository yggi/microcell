#pragma once
// Magnify: the control a finger works on, drawn large while it does. Which way a control is magnified is its
// node's `magnify` in the face, else its kind's:
//   ring   a dial, its value over it
//   track  the track the finger moves along (slide.h's), the cap under the finger, the value beside it
//   words  its name and its value above the finger
//   none   not at all (what a tap does, and a curve, which marks its own handle)
// A face names it, a device draws it; where it goes on the screen is here. Pure.
#include <algorithm>
#include <string>

#include "face.h"

namespace mc::ui {

enum class Magnify : uint8_t { None, Ring, Track, Words, Unknown };

inline Magnify magnifyNamed(const std::string& s) {
  return s == "none" ? Magnify::None : s == "ring" ? Magnify::Ring : s == "track" ? Magnify::Track : s == "words" ? Magnify::Words : Magnify::Unknown;
}

inline Magnify magnifyOf(const Node& n) {
  if (!n.magnify.empty()) return magnifyNamed(n.magnify);
  switch (n.type) {
    case NodeType::Tracks:  // a track's key slid: its volume
    case NodeType::Fader: return Magnify::Track;
    case NodeType::Knob: return n.view == "slider" ? Magnify::Track : n.view == "spinner" || n.view == "upright" || n.view == "segments" ? Magnify::Words : Magnify::Ring;
    case NodeType::Encoder:
    case NodeType::Steps: return Magnify::Words;
    default: return Magnify::None;
  }
}

// `r` moved to lie inside `in`, `margin` pixels off its edges.
inline Rect inside(Rect r, const Rect& in, int margin = 4) {
  r.x = std::max(in.x + margin, std::min(r.x, in.x + in.w - r.w - margin));
  r.y = std::max(in.y + margin, std::min(r.y, in.y + in.h - r.h - margin));
  return r;
}

// A w by h box clear of a finger at (x, y): above it, below it where there is no room above.
inline Rect clearOf(int x, int y, int w, int h, const Rect& in, int off = 70) {
  Rect r{x - w / 2, y - off - h, w, h};
  if (r.y < in.y + 4) r.y = y + off;
  return inside(r, in);
}

}  // namespace mc::ui
