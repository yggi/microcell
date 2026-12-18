#pragma once
// The phone: a real phone first; its bassline is what dialing leaves behind.
// NUMBER: a 12-key keypad. Each key sounds its step as it goes down: digits are scale degrees
// over the bar's chord (0 a rest), * accents the step before, # slides into it; CALL loops the
// number as the 16-step pattern (repeated to fill). Contacts live on the SIM: STORE, then a key,
// keeps the number there; holding a key speed-dials it. DIALTONE: the line's tone and ring as two
// XY pads with their curves (cutoff and resonance; decay and envelope: the track's knobs), the
// three lines (sounds), and the waveform on the LCD. The LCD is a dot matrix (dots.h) with a
// contrast wheel beside it; it is the only part of the phone that cracks. Pure.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <microcell/ui/curves.h>

#include "../band.h"
#include "../sounds.h"
#include "dots.h"
#include "look.h"

namespace cellphone {

using namespace mc::ppu;

class Phone {
public:
  // What is under a finger: a part and its index (part NONE: nothing).
  enum Part : int { NONE = -1, WHEEL, SOFT, KEY, PAD, LINE };
  struct Hit {
    int part = NONE, index = 0;
  };
  // What the finger is on while the phone draws: a part (NONE when up), and whether it has dragged.
  struct Touching {
    int part = NONE, index = 0;
    bool dragged = false;
    bool is(int p, int i) const { return part == p && index == i; }
  };

  using Lcd = dots::Panel<24, 8>;
  using Pad = dots::Panel<12, 7>;
  // The phone's palettes: the keys' (NUMBER) or the pads' (DIALTONE) in 1-3, the LCD's in 5.
  void palettes() {
    using namespace look;
    if (page_ == 0) {
      memphis(p_, 1, m(1, TEAL), m(2, AMBER));
      memphis(p_, 2, m(1, MAGENTA), m(2, CYAN));
      memphis(p_, 3, m(1, ORANGE), m(2, VIOLET));
    } else {
      p_.setBgPalette(1, BLACK, m(0, CYAN), m(0, TEAL), m(2, CYAN));        // TONE: back, grid, under, curve
      p_.setBgPalette(2, BLACK, m(0, MAGENTA), m(0, ROSE), m(2, MAGENTA));  // RING
      memphis(p_, 3, m(1, ORANGE), m(2, VIOLET));
    }
    memphis(p_, 4, m(0, VIOLET), m(2, MAGENTA));  // * 0 #, the soft keys, the lines, the bezel
    lcdContrast();
    memphis(p_, 6, m(2, MAGENTA), m(2, AMBER));   // a key down, the page shown, the line chosen
  }

  // NUMBER: a 12-key keypad. Each key sounds its step as it goes down: digits are scale degrees
  // over the bar's chord (0 a rest), * accents the step before, # slides into it; CALL loops the
  // number as the 16-step pattern (repeated to fill). Contacts live on the SIM: STORE, then a key,
  // keeps the number there; holding a key speed-dials it. DIALTONE: the line's tone and ring as two
  // XY pads with their curves (cutoff and resonance; decay and envelope: the track's knobs), the
  // three lines (sounds), and the waveform on the LCD. The LCD is a dot matrix (dots.h) with a
  // contrast wheel beside it; it is the only part of the phone that cracks.
  static constexpr const char* KEYS = "123456789*0#";
  static constexpr int DIAL_MAX = 48;
  static constexpr int LCD_X = 2, LCD_Y = 3;           // the LCD's cells: 24 x 8 at (2, 3)
  static constexpr int PAD_Y = 17;                     // the pads' cells: 12 x 7 each
  static int padX(int i) { return 2 + i * 14; }
  static int keyX(int k) { return 2 + (k % 3) * 9; }
  static int keyY(int k) { return 15 + (k / 3) * 5; }
  static constexpr int SOFT_X[3] = {1, 11, 20}, SOFT_W[3] = {10, 9, 9};  // the other page, STORE, CLEAR
  static constexpr const char* CONTACT_NAMES[groove::SIM_CONTACTS] = {"MOM", "PIZZA", "TAXI", "MATE", "DR ACID",
                                                                      "BANK", "RADIO", "HOTLINE", "ALIENS"};
  static constexpr uint32_t SHOW_MS = 1500;  // a message on the LCD

  // The LCD and the pads drawn into CHR-RAM tiles: `free` holds at least TILES of them.
  static constexpr int TILES = Lcd::TW * Lcd::TH + 2 * Pad::TW * Pad::TH;
  void bind(const uint16_t* free) {
    lcd_.bind(free);
    pad_[0].bind(free + Lcd::TW * Lcd::TH);
    pad_[1].bind(free + Lcd::TW * Lcd::TH + Pad::TW * Pad::TH);
  }

  Hit hit(int cx, int cy) const {
    if (cx >= 27 && cy >= 2 && cy <= 11) return {WHEEL, 0};  // the contrast wheel
    if (cy >= 12 && cy <= 14)
      for (int i = 0; i < (page_ == 0 ? 3 : 1); ++i)
        if (cx >= SOFT_X[i] && cx < SOFT_X[i] + SOFT_W[i]) return {SOFT, i};
    if (page_ == 0) {
      for (int k = 0; k < 12; ++k)
        if (cx >= keyX(k) && cx < keyX(k) + 8 && cy >= keyY(k) && cy < keyY(k) + 5) return {KEY, k};
      return {};
    }
    if (cy >= PAD_Y - 1 && cy <= PAD_Y + 7)
      for (int i = 0; i < 2; ++i)
        if (cx >= padX(i) - 1 && cx <= padX(i) + 12) return {PAD, i};
    if (cy >= 28 && cy < 33) return {LINE, cx / 10};
    return {};
  }

  // A pad touched at (x, y): its two knobs, where the finger is.
  void padAt(int i, int x, int y) {
    auto clamp = [](int v) { return uint8_t(v < 0 ? 0 : (v > 255 ? 255 : v)); };
    const int x0 = padX(i) * TILE, y1 = (PAD_Y + 7) * TILE - 1;
    const uint8_t kx = clamp((x - x0) * 255 / (12 * TILE - 1)), ky = clamp((y1 - y) * 255 / (7 * TILE - 1));
    uint8_t* knob = band_.sim.tracks[groove::BASS].knob;
    if (i == 0) knob[0] = kx, knob[1] = ky;  // TONE: cutoff, resonance
    else knob[3] = kx, knob[2] = ky;         // RING: decay, envelope
  }

  // A step's value from a group of the number: a digit, then any * and #.
  static uint8_t stepValue(char digit, bool accent, bool slide) {
    const uint8_t d = uint8_t(digit - '0');
    if (!d) return 0;
    return uint8_t(d | (accent ? 0x80 : 0) | (slide ? 0x40 : 0));
  }

  void dialFrom(const uint8_t* pattern) {
    int n = 0;
    for (int i = 0; i < 16; ++i) {
      const uint8_t v = pattern[i];
      const int d = v & 0x3F;
      dial_[n++] = char('0' + (d > 9 ? 9 : d));
      if (v & 0x80) dial_[n++] = '*';
      if ((v & 0x40) && d) dial_[n++] = '#';
    }
    dial_[n] = 0;
    dialing_ = false;
  }

  int dialSteps() const {
    int n = 0;
    for (const char* c = dial_; *c; ++c) n += *c >= '0' && *c <= '9';
    return n;
  }

  // The number as 16 steps (repeated to fill); false if it has no digit.
  bool dialPattern(uint8_t pat[16]) const {
    uint8_t steps[16];
    int n = 0;
    for (int i = 0; dial_[i] && n < 16; ++i) {
      if (dial_[i] < '0' || dial_[i] > '9') continue;
      bool accent = false, slide = false;
      for (int j = i + 1; dial_[j] && !(dial_[j] >= '0' && dial_[j] <= '9'); ++j) accent |= dial_[j] == '*', slide |= dial_[j] == '#';
      steps[n++] = stepValue(dial_[i], accent, slide);
    }
    if (!n) return false;
    for (int i = 0; i < 16; ++i) pat[i] = steps[i % n];
    return true;
  }

  void show(const char* msg, uint32_t ms) {
    snprintf(lcdMsg_, sizeof lcdMsg_, "%s", msg);
    lcdMsgAt_ = ms;
  }

  // A key going down; true if the groove changed (a number stored).
  bool keyDown(int k, uint32_t ms) {
    const char key = KEYS[k];
    keyAppended_ = false;
    band_.dtmf(key);  // the key's own two tones, as a real keypad sends them
    if (storing_) {  // STORE, then the key to keep the number on
      storing_ = false;
      char b[32];
      uint8_t pat[16];
      const int d = key - '1';
      if (d < 0 || d >= groove::SIM_CONTACTS) return show("NOT STORED", ms), false;
      if (!dialPattern(pat)) memcpy(pat, band_.sim.tracks[groove::BASS].pattern, 16);
      groove::Contact& c = band_.sim.book[d];
      c.used = 1;
      memcpy(c.pattern, pat, 16);
      snprintf(b, sizeof b, "STORED: %s", CONTACT_NAMES[d]);
      show(b, ms);
      return true;
    }
    if (!dialing_) dial_[0] = 0, dialing_ = true;  // a new number
    int n = int(strlen(dial_));
    const bool digit = key >= '0' && key <= '9';
    if (digit && dialSteps() >= 16) return false;
    if (!digit && (n == 0 || n >= DIAL_MAX)) return false;  // a modifier needs a step before it
    if (n >= DIAL_MAX) return false;
    dial_[n++] = key, dial_[n] = 0;
    keyAppended_ = true;
    // the step as it now stands, heard at once, and named underneath
    int start = n - 1;
    while (start > 0 && !(dial_[start] >= '0' && dial_[start] <= '9')) --start;
    bool accent = false, slide = false;
    for (int i = start + 1; i < n; ++i) accent |= dial_[i] == '*', slide |= dial_[i] == '#';
    band_.preview(groove::BASS, stepValue(dial_[start], accent, slide));
    static const char* const NAMES[10] = {"REST", "ROOT", "2ND", "3RD", "4TH", "5TH", "6TH", "7TH", "OCTAVE", "9TH"};
    snprintf(subtitle_, sizeof subtitle_, "%s%s", key == '*' ? "ACCENT" : (key == '#' ? "SLIDE" : "NOTE "),
             digit ? NAMES[key - '0'] : "");
    subtitleAt_ = ms;
    return false;
  }

  // A key held: speed dial, the contact on that key called.
  bool speedDial(int k, uint32_t ms) {
    const int d = KEYS[k] - '1';
    if (d < 0 || d >= groove::SIM_CONTACTS) return false;
    char b[32];
    const groove::Contact& c = band_.sim.book[d];
    if (!c.used) {
      if (keyAppended_ && dial_[0]) dial_[strlen(dial_) - 1] = 0;  // the key's digit taken back
      snprintf(b, sizeof b, "NO NUMBER ON %d", d + 1);
      return show(b, ms), false;
    }
    memcpy(band_.sim.tracks[groove::BASS].pattern, c.pattern, 16);
    dialFrom(c.pattern);
    contact_ = d;
    calledAt_ = ms;
    snprintf(b, sizeof b, "CALLING %s", CONTACT_NAMES[d]);
    show(b, ms);
    band_.touchSound(Band::FIX, 40);
    return true;
  }

  // CLEAR: dialing, the last key taken back; on a call, the call ended (the line goes quiet).
  bool clearKey(uint32_t ms) {
    storing_ = false;
    const int n = int(strlen(dial_));
    if (dialing_ && n) {
      dial_[n - 1] = 0;
      return false;
    }
    memset(band_.sim.tracks[groove::BASS].pattern, 0, 16);
    dial_[0] = 0, dialing_ = true, contact_ = -1;
    show("CALL ENDED", ms);
    return true;
  }

  // CALL: the number dialed becomes the pattern, looped to fill 16 steps.
  bool call(uint32_t ms) {
    uint8_t pat[16];
    if (!dialPattern(pat)) return false;
    memcpy(band_.sim.tracks[groove::BASS].pattern, pat, 16);
    dialing_ = false;
    contact_ = -1;
    for (int i = 0; i < groove::SIM_CONTACTS; ++i)
      if (band_.sim.book[i].used && memcmp(band_.sim.book[i].pattern, pat, 16) == 0) contact_ = i;
    calledAt_ = ms;
    char b[32];
    snprintf(b, sizeof b, "CALLING %s", contact_ >= 0 ? CONTACT_NAMES[contact_] : "...");
    show(b, ms);
    return true;
  }

  // The LCD's palette at a contrast: gap, off, ghost, on. The wheel turns the sound too (Band::setContrast).
  void setContrast(int c) {
    contrast_ = c < 0 ? 0 : (c > 4 ? 4 : c);
    lcdContrast();
  }
  int contrast() const { return contrast_; }

private:
  void lcdContrast() {
    using namespace look;
    band_.setContrast(uint8_t(contrast_));
    static const uint8_t C[5][4] = {
        {m(2, LCD), m(3, LCD), m(3, LCD), m(2, LCD)}, {m(2, LCD), m(3, LCD), m(2, LCD), m(1, LCD)},
        {m(2, LCD), m(3, LCD), m(2, LCD), m(0, LCD)}, {m(1, LCD), m(2, LCD), m(1, LCD), m(0, LCD)},
        {m(1, LCD), m(1, LCD), m(0, LCD), BLACK},
    };
    const uint8_t* c = C[contrast_ % 5];
    p_.setBgPalette(5, c[0], c[1], c[2], c[3]);
  }

  void drawLcd(int ox) {
    using namespace look;
    const groove::Track& tr = band_.sim.tracks[groove::BASS];
    Lcd& l = lcd_;
    l.clear();
    char b[40];
    const bool msg = lcdMsg_[0] && now_ - lcdMsgAt_ < SHOW_MS;
    if (page_ == 0) {
      if (msg) snprintf(b, sizeof b, "%s", lcdMsg_);
      else if (storing_) snprintf(b, sizeof b, "STORE TO KEY 1-9");
      else if (dialing_) snprintf(b, sizeof b, "DIALING");
      else {
        const uint32_t s = (now_ - calledAt_) / 1000;
        snprintf(b, sizeof b, "CONNECTED %02u:%02u", unsigned(s / 60 % 100), unsigned(s % 60));
      }
      l.text(0, 0, b);
      const int n = int(strlen(dial_)), from = n > 12 ? n - 12 : 0;
      l.big(0, 8, dial_ + from);
      if (dialing_ && (frames_ / 8) % 2) l.fill((n - from) * 8, 15, 7, 1);  // the cursor
      // the number as steps: a rest low, a note, an accent taller, a slide joined on
      const int now = int(band_.step() % 16);
      if (!dialing_) {  // on a call: the digit sounding now, lit up in the number
        int digits = 0;
        for (int i = 0; dial_[i]; ++i) digits += dial_[i] >= '0' && dial_[i] <= '9';
        for (int i = 0, k = 0; dial_[i] && digits; ++i) {
          if (dial_[i] < '0' || dial_[i] > '9') continue;
          if (k++ == now % (digits < 16 ? digits : 16) && i >= from) {
            const char one[2] = {dial_[i], 0};
            l.fill((i - from) * 8 - 1, 7, 9, 10);
            l.big((i - from) * 8, 8, one, 0);
          }
        }
      }
      for (int i = 0; i < 16; ++i) {
        const uint8_t v = tr.pattern[i];
        const int x = i * 6 + 1;
        if (!(v & 0x3F)) l.fill(x, 22, 4, 1);
        else l.fill(x, (v & 0x80) ? 18 : 20, 4, (v & 0x80) ? 5 : 3);
        if ((v & 0x40) && (v & 0x3F) && i > 0) l.fill(x - 2, 21, 2, 1);
        if (i == now) l.fill(x, 24, 4, 1);
      }
      if (now_ - subtitleAt_ < SHOW_MS && subtitle_[0]) snprintf(b, sizeof b, "%s", subtitle_);
      else if (contact_ >= 0 && !dialing_) snprintf(b, sizeof b, "%s", CONTACT_NAMES[contact_]);
      else {
        char chord[8];
        groove::chordName(band_.sim.settings, band_.sim.settings.loop.bar[(band_.step() / 16) % groove::LOOP_BARS], chord);
        snprintf(b, sizeof b, "CHORD %s", chord);
      }
      l.text(0, 27, b);
    } else {
      snprintf(b, sizeof b, "LINE %d %.17s", tr.sound % 3 + 1, sounds::soundOf(groove::BASS, tr.sound).preset.name);
      l.text(0, 0, msg ? lcdMsg_ : b);
      // the line's waveform, held still on its rising edge
      int8_t s[Band::SCOPE];
      band_.scope(s);
      const bool flat = band_.closed(groove::BASS) || band_.sim.tracks[groove::BASS].mute;
      int from = 0;
      for (int i = 1; i < Band::SCOPE - Lcd::DW; ++i)
        if (s[i - 1] < 0 && s[i] >= 0) {
          from = i;
          break;
        }
      int peak = 16;  // the scope's gain follows the line, a quiet one shown as a ripple
      for (int x = 0; x < Lcd::DW; ++x) peak = s[from + x] > peak ? s[from + x] : (-s[from + x] > peak ? -s[from + x] : peak);
      int py = 19;
      for (int x = 0; x < Lcd::DW; ++x) {
        const int y = flat ? 19 : 19 - s[from + x] * 11 / peak;
        if (x) l.line(x - 1, py, x, y);
        py = y;
      }
    }
    l.place(p_, F, ox + LCD_X, LCD_Y, 5);
    l.commit(p_, chr_, LCD_X * TILE, LCD_Y * TILE, true);
  }

  // The TONE pad: a low-pass's response over frequency (log), its cutoff and resonance the handle.
  // The RING pad: the envelope's shape over time, its decay and amount the handle.
  void drawPads(int ox) {
    using namespace look;
    const uint8_t* knob = band_.sim.tracks[groove::BASS].knob;
    for (int i = 0; i < 2; ++i) {
      Pad& d = pad_[i];
      d.clear();
      const int W = Pad::DW, H = Pad::DH;
      for (int x = 0; x < W; x += 2)
        for (int g = 1; g < 4; ++g) d.dot(x, g * H / 4, 1);
      for (int y = 0; y < H; y += 2)
        for (int g = 1; g < 4; ++g) d.dot(g * W / 4, y, 1);
      int hx, hy, prev = -1;
      if (i == 0) {
        const float xc = knob[0] * (W - 1) / 255.0f, q = 0.7f + knob[1] * 7.0f / 255.0f;
        for (int x = 0; x < W; ++x) {
          const float db = mc::ui::curve::lowpassDb((x - xc) / 8.0f, q);
          int y = int(12 - db * 0.7f);
          y = y < 0 ? 0 : (y > H - 1 ? H - 1 : y);
          d.fill(x, y + 1, 1, H - 1 - y, 2);
          d.line(x ? x - 1 : x, prev < 0 ? y : prev, x, y, 3);
          prev = y;
        }
        hx = knob[0] * (W - 1) / 255, hy = H - 1 - knob[1] * (H - 1) / 255;
      } else {
        const float tau = 2.0f + knob[3] * 30.0f / 255.0f, peak = 3.0f + knob[2] * (H - 4) / 255.0f;
        mc::ui::curve::Envelope env;  // a pluck: up in two dots, down with the decay knob, no sustain
        env.attack = 2, env.decay = 4 * tau, env.sustain = 0;
        for (int x = 0; x < W; ++x) {
          const float v = peak * env.at(float(x + 1));
          int y = H - 1 - int(v);
          y = y < 0 ? 0 : y;
          d.fill(x, y + 1, 1, H - 1 - y, 2);
          d.line(x ? x - 1 : x, prev < 0 ? y : prev, x, y, 3);
          prev = y;
        }
        hx = knob[3] * (W - 1) / 255, hy = H - 1 - knob[2] * (H - 1) / 255;
      }
      const bool held = touching_.is(PAD, i) && (frames_ / 4) % 2;
      for (int k = -2; k <= 2; ++k) d.dot(hx + k, hy - 2, held ? 0 : 3), d.dot(hx + k, hy + 2, held ? 0 : 3), d.dot(hx - 2, hy + k, held ? 0 : 3),
          d.dot(hx + 2, hy + k, held ? 0 : 3);
      d.place(p_, F, ox + padX(i), PAD_Y, uint8_t(1 + i));
      d.commit(p_, chr_, padX(i) * TILE, PAD_Y * TILE, false);
    }
  }

public:
  // The phone drawn at `ox`; `touching`: what the finger is on.
  void draw(int ox, uint32_t frames, uint32_t now, Touching touching) {
    using namespace look;
    frames_ = frames, now_ = now, touching_ = touching;
    const groove::Track& tr = band_.sim.tracks[groove::BASS];
    if (!dialInit_) dialFrom(tr.pattern), dialInit_ = true, calledAt_ = now_;
    char b[32];
    // the LCD in its bezel, the contrast wheel beside it
    p_.fill(F, ox, 2, COLS, 35, 0);
    mc::ppu::frame(p_, F, ox + 1, 2, 26, 10, T::INSET, 4);
    drawLcd(ox);
    const bool turning = touching_.is(WHEEL, 0);
    for (int y = 2; y <= 11; ++y) {
      const bool lit = y == 11 - contrast_ * 2;
      const uint16_t t = ((y + contrast_) % 2) ? T::RULE : T::SOLID1;
      p_.put(F, ox + 27, y, cell(lit ? T::SOLID3 : t, turning ? 6 : 4));
      p_.put(F, ox + 28, y, cell(lit ? T::SOLID3 : t, turning ? 6 : 4));
    }
    // the soft keys under the LCD: the other page; on NUMBER, STORE and CLEAR
    static const char* const LABELS[2][3] = {{"DIALTONE", "STORE", "CLEAR"}, {"NUMBER", "", ""}};
    for (int i = 0; i < 3; ++i) {
      const char* label = LABELS[page_][i];
      if (!*label) continue;
      const bool sel = i == 1 && storing_;
      const uint8_t pal = sel ? 6 : 4;
      block(p_, F, ox + SOFT_X[i], 12, SOFT_W[i], 3, pal, touching_.is(SOFT, i) && !touching_.dragged);
      p_.fill(F, ox + SOFT_X[i] + 1, 13, SOFT_W[i] - 2, 1, cell(' ', pal));
      textCentered(p_, F, ox + SOFT_X[i] + 1, SOFT_W[i] - 2, 13, label, pal, true);
    }
    if (page_ == 0) {
      static const char* const letters[12] = {"", "ABC", "DEF", "GHI", "JKL", "MNO", "PQRS", "TUV", "WXYZ", "", "+", ""};
      for (int k = 0; k < 12; ++k) {
        const int x = ox + keyX(k), y = keyY(k);
        const bool down = touching_.is(KEY, k);
        const uint8_t pal = down ? 6 : (k >= 9 ? 4 : uint8_t(1 + k % 3));
        block(p_, F, x, y, 8, 5, pal, down);
        p_.fill(F, x + 1, y + 1, 6, 3, cell(' ', pal));
        look::big(p_, F, x + 3, y + 1, KEYS[k], pal);
        textCentered(p_, F, x + 1, 6, y + 3, letters[k], pal, true);
      }
    } else {
      static const char* const PADS[2] = {"TONE", "RING"};
      for (int i = 0; i < 2; ++i) {
        const int x = ox + padX(i);
        text(p_, F, x, PAD_Y - 2, PADS[i], 0);
        mc::ppu::frame(p_, F, x - 1, PAD_Y - 1, 14, 9, T::INSET, uint8_t(1 + i));
        const uint8_t* k = tr.knob;
        snprintf(b, sizeof b, i == 0 ? "CUT %2d RES %2d" : "DEC %2d ENV %2d", ((i == 0 ? k[0] : k[3]) * 100) >> 8,
                 ((i == 0 ? k[1] : k[2]) * 100) >> 8);
        text(p_, F, x - 1, PAD_Y + 8, b, 0);
      }
      drawPads(ox);
      for (int k = 0; k < 3; ++k) {
        const int x = ox + 1 + k * 10;
        const bool sel = tr.sound % 3 == k;
        const uint8_t pal = sel ? 6 : 4;
        block(p_, F, x, 28, 9, 5, pal, touching_.is(LINE, k) && !touching_.dragged);
        p_.fill(F, x + 1, 29, 7, 3, cell(' ', pal));
        snprintf(b, sizeof b, "LINE %d", k + 1);
        textCentered(p_, F, x + 1, 7, 29, b, pal, true);
        snprintf(b, sizeof b, "%.6s", sounds::soundOf(groove::BASS, uint8_t(k)).preset.name);
        textCentered(p_, F, x + 1, 7, 31, b, pal, true);
      }
    }
  }

  // The soft keys under the LCD: 0 the other page; on NUMBER, 1 STORE and 2 CLEAR. True if the
  // groove changed.
  bool soft(int i, uint32_t ms) {
    if (i == 0) {
      page_ ^= 1, storing_ = false;
      palettes();
      return false;
    }
    if (page_ != 0) return false;
    if (i == 1) storing_ = !storing_;
    else if (i == 2) return clearKey(ms);
    return false;
  }
  int page() const { return page_; }
  bool storing() const { return storing_; }
  bool dialing() const { return dialing_; }
  const char* rightKey() const { return page_ == 0 ? (dialing_ ? "CALL" : "REDIAL") : ""; }

  Phone(Ppu& p, tiles::Chr& chr, Band& band) : p_(p), chr_(chr), band_(band) {}

private:
  Ppu& p_;
  tiles::Chr& chr_;
  Band& band_;
  char dial_[DIAL_MAX + 1] = {};
  bool dialing_ = false, dialInit_ = false, storing_ = false, keyAppended_ = false;
  int page_ = 0, contrast_ = 2, contact_ = -1;
  uint32_t calledAt_ = 0, lcdMsgAt_ = 0, subtitleAt_ = 0, frames_ = 0, now_ = 0;
  char lcdMsg_[32] = {}, subtitle_[24] = {};
  Touching touching_;
  Lcd lcd_;
  Pad pad_[2];
};

}  // namespace cellphone
