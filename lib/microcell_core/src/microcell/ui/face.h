#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "hues.h"
#include "json.h"

// A device's face as data, in cell-universe's DeviceFace shape (src/core/devices/device-face.ts @ 63579eb):
// a grid of named areas (`columns`, `areas` as CSS writes grid-template-areas), each holding keys (idle, or
// choosing what the face shows), a part (a panel by name, `{choice}` the choice made) or the device's
// screen line; the panels' controls bound by NRPN, as cell-universe's microcell faces bind them
// (remote.ts: `{ kind: 'nrpn', number, range, channel }`). One file is the face cell-universe draws and
// the face a device draws. Read from JSON (json.h), laid out into rectangles here; drawing is the
// device's. Its problems and its layout are the family's face contract, version 1 (yggi/music-commons
// contracts/face, #97 @ ecf80f1), whose vectors test/test_ui runs. Pure.
namespace mc::ui {

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

// What a panel's control is. Knob, Fader, Button, Switch, Xy, Pads, Keyboard and Label are webmidi's;
// Touchpad (a surface whose two ways each set something: notes, chords, values), Steps (the active track's steps), Tracks (a key per track, choosing the active one), Program (the
// active track's sound, picked from its gear's list), Perform (the performance effects, held or
// latched), Encoder (an encoder of one of the controller's banks, `bank` and `enc`, turned as the
// controller's), Drums (the drum lanes to choose from), Euclid (the Euclidean lanes and the chosen
// one's steps), Cells (the Cells piece's bars), Song (the song playing, `view` saying
// what of it: "order", "scenes", "clips", or a key: "onward", "bars", "times", "soon",
// "vary", "cut"), Action (a tool, by its id) and Curve (a shape drawn
// from several controls, each binding's `role` saying which, dragged by its handles) are a
// brain's, and a face that cell-universe draws shows them as it shows any type it doesn't know.
enum class NodeType : uint8_t { Knob, Fader, Button, Switch, Xy, Pads, Keyboard, Touchpad, Steps, Tracks, Program, Perform, Encoder, Drums, Euclid, Cells, Song, Action, Curve, Label, Unknown };

struct Binding {
  uint16_t nrpn = 0;
  uint8_t channel = 1;
  char axis = 0;        // 'x' or 'y' on an Xy, else 0
  bool follow = false;  // `"follow": "track"`, a brain's own: the active track's control, `number` being track 1's
  std::string role;     // what the control is to a curve ("cutoff", "attack", ...), a brain's own
};

struct Node {
  NodeType type = NodeType::Unknown;
  std::string id, label;
  std::vector<Binding> bind;
  uint8_t size = 1;  // columns it spans
  uint8_t rows = 1;  // rows it spans (a brain's own; webmidi's Xy says size alone)
  uint8_t low = 48, high = 72;  // a keyboard's lowest and highest note (webmidi's defaults)
  std::string bank;             // an encoder's bank, by the device's name for it
  uint8_t enc = 0;              // an encoder's number in its bank, from 0
  // How a device draws and plays it, each a device's own, ignored where unknown (cell-universe
  // draws the webmidi type): `view` a way to draw it ("spinner", "upright" (one that goes up and down), "slider",
  // "segments", "cycle" (a tap is the next) or "presets" for a knob, "one" (the active one alone) for the tracks; the
  // shape of a curve: "lowpass", "envelope", "vibrato"), `hold` what holding it does ("reset" its
  // value, "none", "confirm": an action that fires only when held, "mute" a track), `tint` its
  // colour (0xRRGGBB, 0 the page's: "#rrggbb" or a hue's name, hues.h), `format` how its value
  // reads ("note": a MIDI note's name), `magnify` how it is drawn large while a finger works on it
  // (magnify.h: "ring", "track", "words", "none").
  std::string view, hold, format, magnify;
  uint32_t tint = 0;
  // A brain's own too. `way` ("x" or "y"): it sets that way of the touchpad beside it, and is drawn as its.
  // `when`: shown only while one of these controls has one of its values (`"when": [{ "number": nrpn,
  // "values": [1, 2] }]`); the others keep their places, so what takes turns in one place has one size.
  char way = 0;
  struct When {
    uint16_t nrpn = 0;
    std::vector<int> values;
  };
  std::vector<When> when;
  // A knob's: the values it offers, in order (a route's engines, not every route there is); none, its whole range.
  std::vector<int> values;
};

struct Panel {
  std::string id, name;
  uint8_t channel = 1;
  uint8_t columns = 0;  // 0: all in one row
  std::vector<Node> nodes;
  // Parts shown instead of it while a control has a value (`"instead": [{ "number": nrpn, "value": 1,
  // "part": "name" }]`), a brain's own: a page with two faces, chosen by a control on both. With `"follow": "track"`
  // the control is the active track's (its number then the first track's): a page with a face for each kind of track.
  struct Instead {
    uint16_t nrpn = 0;
    int value = 0;
    std::string part;
    bool follow = false;
  };
  std::vector<Instead> instead;
};

struct FaceKey {
  std::string label, legend, choice;  // choice set: a key that chooses
};

struct Cell {
  enum class Kind : uint8_t { Keys, Part, Screen };
  Kind kind = Kind::Screen;
  std::vector<FaceKey> keys;
  uint8_t columns = 1;
  bool tall = false;
  std::string part;
};

struct Choice {
  std::string id, label;
  uint32_t tint = 0;  // 0xRRGGBB, 0 none
};

struct Look {
  uint32_t face = 0x17181c, key = 0x22242a, ink = 0xe8e9ee, line = 0x3a3d44, accent = 0x5ad1ff;
};

struct Face {
  std::vector<Choice> choices;
  std::string chosen;
  std::vector<float> columns;                    // a share, or AUTO
  std::vector<std::vector<std::string>> areas;   // rows of area names
  std::vector<std::pair<std::string, Cell>> cells;
  std::vector<std::pair<std::string, Panel>> parts;
  Look look;

  static constexpr float AUTO = -1;

  const Cell* cell(const std::string& name) const {
    for (const auto& c : cells)
      if (c.first == name) return &c.second;
    return nullptr;
  }
  const Panel* part(const std::string& name) const {
    for (const auto& p : parts)
      if (p.first == name) return &p.second;
    return nullptr;
  }
};

// The part an area shows for a choice.
inline std::string partFor(const std::string& tmpl, const std::string& choice) {
  std::string out = tmpl;
  const std::string key = "{choice}";
  for (size_t at = out.find(key); at != std::string::npos; at = out.find(key, at + choice.size()))
    out.replace(at, key.size(), choice);
  return out;
}

// ---------------------------------------------------------------------------------------------------
// Reading

namespace detail {
inline uint32_t colour(const json::Value& v, uint32_t fallback) { return hue::parse(v.str().c_str(), fallback); }
inline NodeType typeOf(const std::string& t) {
  if (t == "knob") return NodeType::Knob;
  if (t == "fader") return NodeType::Fader;
  if (t == "button") return NodeType::Button;
  if (t == "program") return NodeType::Program;
  if (t == "perform") return NodeType::Perform;
  if (t == "encoder") return NodeType::Encoder;
  if (t == "drums") return NodeType::Drums;
  if (t == "euclid") return NodeType::Euclid;
  if (t == "cells") return NodeType::Cells;
  if (t == "song") return NodeType::Song;
  if (t == "action") return NodeType::Action;
  if (t == "curve") return NodeType::Curve;
  if (t == "switch") return NodeType::Switch;
  if (t == "xy") return NodeType::Xy;
  if (t == "pads") return NodeType::Pads;
  if (t == "keyboard") return NodeType::Keyboard;
  if (t == "touchpad") return NodeType::Touchpad;
  if (t == "steps") return NodeType::Steps;
  if (t == "tracks") return NodeType::Tracks;
  if (t == "label") return NodeType::Label;
  return NodeType::Unknown;
}
inline uint8_t small(const json::Value& v, uint8_t fallback) {
  const double n = v.num(fallback);
  return static_cast<uint8_t>(n < 0 ? 0 : n > 255 ? 255 : n);
}
// A panel's children: controls, and groups whose controls join the panel (their columns its own).
inline void readChildren(const json::Value& kids, Panel& out) {
  for (const auto& k : kids.items) {
    if (!k["group"].isNull()) {
      if (k["columns"].isNumber()) out.columns = small(k["columns"], 0);
      readChildren(k["children"], out);
      continue;
    }
    Node n;
    n.type = typeOf(k["type"].str());
    n.id = k["id"].str();
    n.label = k["label"].str();
    n.size = small(k["size"], 1);
    n.rows = small(k["rows"], 1);
    if (n.size == 0) n.size = 1;
    if (n.rows == 0) n.rows = 1;
    n.low = small(k["low"], 48);
    n.high = small(k["high"], 72);
    if (n.high < n.low) n.high = n.low;
    n.bank = k["bank"].str();
    n.enc = small(k["enc"], 0);
    n.view = k["view"].str();
    n.hold = k["hold"].str();
    n.format = k["format"].str();
    n.magnify = k["magnify"].str();
    n.tint = colour(k["tint"], 0);
    const std::string& way = k["way"].str();
    n.way = way.empty() ? 0 : way[0];
    for (const auto& v : k["values"].items) n.values.push_back(static_cast<int>(v.num(0)));
    for (const auto& w : k["when"].items) {
      Node::When c;
      c.nrpn = static_cast<uint16_t>(w["number"].num(0));
      for (const auto& v : w["values"].items) c.values.push_back(static_cast<int>(v.num(0)));
      n.when.push_back(std::move(c));
    }
    for (const auto& b : k["bind"].items) {
      if (b["kind"].str() != "nrpn") continue;
      Binding bd;
      bd.nrpn = static_cast<uint16_t>(b["number"].num(0));
      bd.channel = small(b["channel"], out.channel);
      const std::string& axis = b["axis"].str();
      bd.axis = axis.empty() ? 0 : axis[0];
      bd.follow = b["follow"].str() == "track";
      bd.role = b["role"].str();
      n.bind.push_back(bd);
    }
    out.nodes.push_back(std::move(n));
  }
}
}  // namespace detail

// A face from its JSON (DeviceFace's keys); false with `error` when its shape is wrong. What is
// wrong with a face that reads is faceProblems' to say.
inline bool readFace(const json::Value& v, Face& out, std::string& error) {
  if (!v.isObject()) { error = "a face is an object"; return false; }
  out = Face{};
  for (const auto& c : v["choices"].items)
    out.choices.push_back({c["id"].str(), c["label"].str(), detail::colour(c["tint"], 0)});
  out.chosen = v["chosen"].str();
  for (const auto& c : v["columns"].items)
    out.columns.push_back(c.isString() && c.s == "auto" ? Face::AUTO : static_cast<float>(c.num(1)));
  for (const auto& row : v["areas"].items) {
    std::vector<std::string> names;
    const std::string& s = row.str();
    size_t i = 0;
    while (i < s.size()) {
      while (i < s.size() && s[i] == ' ') ++i;
      size_t j = i;
      while (j < s.size() && s[j] != ' ') ++j;
      if (j > i) names.emplace_back(s.substr(i, j - i));
      i = j;
    }
    out.areas.push_back(std::move(names));
  }
  for (const auto& m : v["cells"].members) {
    Cell c;
    const std::string& kind = m.second["kind"].str();
    if (kind == "keys") {
      c.kind = Cell::Kind::Keys;
      c.columns = detail::small(m.second["columns"], 1);
      c.tall = m.second["tall"].flag();
      for (const auto& k : m.second["keys"].items) c.keys.push_back({k["label"].str(), k["legend"].str(), k["choice"].str()});
    } else if (kind == "part") {
      c.kind = Cell::Kind::Part;
      c.part = m.second["part"].str();
    } else if (kind == "screen") {
      c.kind = Cell::Kind::Screen;
    } else {
      error = "area " + m.first + ": no kind " + kind;
      return false;
    }
    out.cells.emplace_back(m.first, std::move(c));
  }
  for (const auto& m : v["parts"].members) {
    Panel p;
    p.id = m.second["id"].str();
    p.name = m.second["name"].str();
    p.channel = detail::small(m.second["channel"], 1);
    detail::readChildren(m.second["children"], p);
    // the panel's own columns before a group's (the hub's face contract)
    if (m.second["columns"].isNumber() && detail::small(m.second["columns"], 0) > 0) p.columns = detail::small(m.second["columns"], 0);
    for (const auto& i : m.second["instead"].items)
      p.instead.push_back({static_cast<uint16_t>(i["number"].num(0)), static_cast<int>(i["value"].num(0)), i["part"].str(), i["follow"].str() == "track"});
    out.parts.emplace_back(m.first, std::move(p));
  }
  const auto& look = v["look"];
  out.look.face = detail::colour(look["face"], out.look.face);
  out.look.key = detail::colour(look["key"], out.look.key);
  out.look.ink = detail::colour(look["ink"], out.look.ink);
  out.look.line = detail::colour(look["line"], out.look.line);
  out.look.accent = detail::colour(look["accent"], out.look.accent);
  return true;
}

inline bool readFace(const std::string& text, Face& out, std::string& error) {
  json::Reader r;
  json::Value v;
  if (!r.parse(text, v)) {
    error = "JSON at " + std::to_string(r.errorAt) + ": " + r.error;
    return false;
  }
  return readFace(v, out, error);
}

// What is wrong with a face, in words, as cell-universe's faceProblems says it (device-face.ts), and
// that each area is a rectangle. Empty when it stands.
inline std::vector<std::string> faceProblems(const Face& f) {
  std::vector<std::string> problems;
  for (const auto& r : f.areas)
    if (r.size() != f.columns.size()) {
      problems.push_back("each row has " + std::to_string(f.columns.size()) + " areas");
      break;
    }
  std::vector<std::string> seen;
  for (const auto& r : f.areas)
    for (const auto& n : r)
      if (n != "." && !f.cell(n)) {
        bool dup = false;
        for (const auto& s : seen) dup |= s == n;
        if (!dup) problems.push_back("area " + n + " is not described");
        seen.push_back(n);
      }
  auto isChoice = [&](const std::string& id) {
    for (const auto& c : f.choices)
      if (c.id == id) return true;
    return false;
  };
  if (!isChoice(f.chosen)) problems.push_back("the choice made first, " + f.chosen + ", is not a choice");
  for (const auto& c : f.cells) {
    if (c.second.kind == Cell::Kind::Part) {
      const bool templ = c.second.part.find("{choice}") != std::string::npos;
      if (templ) {
        for (const auto& ch : f.choices)
          if (!f.part(partFor(c.second.part, ch.id))) problems.push_back("area " + c.first + ": no part " + partFor(c.second.part, ch.id));
      } else if (!f.part(c.second.part)) {
        problems.push_back("area " + c.first + ": no part " + c.second.part);
      }
    }
    if (c.second.kind == Cell::Kind::Keys)
      for (const auto& k : c.second.keys)
        if (!k.choice.empty() && !isChoice(k.choice)) problems.push_back("area " + c.first + ": no choice " + k.choice);
  }
  // each area a rectangle: every grid cell inside its bounds names it
  for (const auto& c : f.cells) {
    int r0 = -1, r1 = -1, c0 = 1 << 30, c1 = -1;
    for (size_t r = 0; r < f.areas.size(); ++r)
      for (size_t k = 0; k < f.areas[r].size(); ++k)
        if (f.areas[r][k] == c.first) {
          if (r0 < 0) r0 = static_cast<int>(r);
          r1 = static_cast<int>(r);
          c0 = std::min(c0, static_cast<int>(k));
          c1 = std::max(c1, static_cast<int>(k));
        }
    if (r0 < 0) continue;
    bool rect = true;
    for (int r = r0; r <= r1; ++r)
      for (int k = c0; k <= c1; ++k)
        rect &= k < static_cast<int>(f.areas[r].size()) && f.areas[r][k] == c.first;
    if (!rect) problems.push_back("area " + c.first + " is not a rectangle");
  }
  return problems;
}

// ---------------------------------------------------------------------------------------------------
// Laying out

struct PlacedArea {
  std::string name;
  Rect r;
};

// The face's areas as rectangles inside `bounds`: an `auto` column as wide as `autoWidth(cell)` says
// for the widest area alone in it, the rest of the width shared by the columns' shares; rows of equal
// height; `gap` between columns and rows.
template <typename AutoWidth>
std::vector<PlacedArea> layoutFace(const Face& f, Rect bounds, int gap, AutoWidth autoWidth) {
  const int nc = static_cast<int>(f.columns.size()), nr = static_cast<int>(f.areas.size());
  std::vector<PlacedArea> out;
  if (nc == 0 || nr == 0) return out;
  std::vector<int> widths(nc, 0);
  int fixed = gap * (nc - 1);
  float shares = 0;
  for (int k = 0; k < nc; ++k) {
    if (f.columns[k] == Face::AUTO) {
      for (int r = 0; r < nr; ++r) {
        if (k >= static_cast<int>(f.areas[r].size())) continue;
        const std::string& n = f.areas[r][k];
        const bool alone = (k == 0 || f.areas[r][k - 1] != n) && (k + 1 >= nc || k + 1 >= static_cast<int>(f.areas[r].size()) || f.areas[r][k + 1] != n);
        if (alone && n != ".")
          if (const Cell* c = f.cell(n)) widths[k] = std::max(widths[k], autoWidth(*c));
      }
      fixed += widths[k];
    } else {
      shares += f.columns[k];
    }
  }
  // the shared width handed out so the columns add up to it exactly (the rounding to the last)
  const int free = std::max(0, bounds.w - fixed);
  float before = 0;
  for (int k = 0; k < nc; ++k)
    if (f.columns[k] != Face::AUTO) {
      const int a = shares > 0 ? static_cast<int>(free * before / shares + 0.5f) : 0;
      before += f.columns[k];
      const int b = shares > 0 ? static_cast<int>(free * before / shares + 0.5f) : 0;
      widths[k] = b - a;
    }
  std::vector<int> xs(nc + 1, bounds.x);
  for (int k = 0; k < nc; ++k) xs[k + 1] = xs[k] + widths[k] + gap;
  const int rowH = (bounds.h - gap * (nr - 1)) / nr;
  for (const auto& c : f.cells) {
    int r0 = -1, r1 = -1, c0 = nc, c1 = -1;
    for (int r = 0; r < nr; ++r)
      for (int k = 0; k < static_cast<int>(f.areas[r].size()) && k < nc; ++k)
        if (f.areas[r][k] == c.first) {
          if (r0 < 0) r0 = r;
          r1 = r;
          c0 = std::min(c0, k);
          c1 = std::max(c1, k);
        }
    if (r0 < 0) continue;
    Rect rr;
    rr.x = xs[c0];
    rr.w = xs[c1] + widths[c1] - xs[c0];
    rr.y = bounds.y + r0 * (rowH + gap);
    rr.h = (r1 - r0 + 1) * rowH + (r1 - r0) * gap;
    out.push_back({c.first, rr});
  }
  return out;
}

struct PlacedNode {
  const Node* node;
  Rect r;
};

// A panel's controls in its rectangle: a grid `columns` wide (all in one row when 0), each control
// taking the first place its size (columns) and rows fit, left to right, top to bottom; rows of equal height.
// `shown` says which of them are there now (Node::when).
template <typename Shown>
std::vector<PlacedNode> layoutPanel(const Panel& p, Rect bounds, int gap, Shown shown) {
  std::vector<PlacedNode> out;
  std::vector<const Node*> nodes;
  for (const auto& n : p.nodes)
    if (shown(n)) nodes.push_back(&n);
  int cols = p.columns;
  if (cols == 0)
    for (const auto* n : nodes) cols += n->size;
  if (cols <= 0) return out;
  std::vector<std::vector<bool>> used;
  struct Spot { int col, row; };
  std::vector<Spot> spots;
  for (const auto* n : nodes) {
    const int w = std::min<int>(n->size, cols), h = n->rows;
    for (int row = 0;; ++row) {
      bool placed = false;
      for (int col = 0; col + w <= cols && !placed; ++col) {
        bool fits = true;
        for (int r = row; r < row + h && fits; ++r)
          for (int k = col; k < col + w && fits; ++k) fits = !(r < static_cast<int>(used.size()) && used[r][k]);
        if (!fits) continue;
        while (static_cast<int>(used.size()) < row + h) used.emplace_back(cols, false);
        for (int r = row; r < row + h; ++r)
          for (int k = col; k < col + w; ++k) used[r][k] = true;
        spots.push_back({col, row});
        placed = true;
      }
      if (placed) break;
    }
  }
  const int rows = static_cast<int>(used.size());
  if (rows == 0) return out;
  const int cw = (bounds.w - gap * (cols - 1)) / cols, rh = (bounds.h - gap * (rows - 1)) / rows;
  for (size_t i = 0; i < nodes.size(); ++i) {
    const Node& n = *nodes[i];
    const int w = std::min<int>(n.size, cols);
    Rect r;
    r.x = bounds.x + spots[i].col * (cw + gap);
    r.y = bounds.y + spots[i].row * (rh + gap);
    r.w = w * cw + (w - 1) * gap;
    r.h = n.rows * rh + (n.rows - 1) * gap;
    out.push_back({&n, r});
  }
  return out;
}
inline std::vector<PlacedNode> layoutPanel(const Panel& p, Rect bounds, int gap) {
  return layoutPanel(p, bounds, gap, [](const Node&) { return true; });
}

}  // namespace mc::ui
