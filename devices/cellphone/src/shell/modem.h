#pragma once
// The modem: a data session to a bulletin board, and the noise and ambience of the groove are
// its line (dialup.h plays the NOISE track). A terminal on top shows the session; under it the
// modem's front panel lights (HS AA CD OH RD SD TR MR), the BAUD and ENCODING knobs and the LINE
// switch, the packet being sent (two bytes, sixteen bits: the track's sixteen steps, each a
// quiet carrier 0, a burst 1 or a long burst = held), and the AT commands as keys:
//
//   ATDT dial the BBS (a fill: the dial tone, the number in DTMF, the handshake), ATA answer (the
//   handshake alone), +++ escape (the data stops, the carrier drones; again: back online), ATH
//   hang up, ATZ reset (the modem retrains).
//
// Dialing or answering lets the modem into the groove (the track's mute off). Pure.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../band.h"
#include "look.h"

namespace cellphone {

using namespace mc::ppu;

class Modem {
public:
  static constexpr int TERM_ROW = 2, TERM_H = 15, LINES = TERM_H - 2, LINE_W = 26;
  static constexpr int LED_ROW = 18, KNOB_ROW = 21, BITS_ROW = 27, KEYS_ROW = 32;
  static constexpr int BAUD_ID = 0, ENC_ID = 1, LINE_ID = 2, BIT_ID = 8, CMD_ID = 32;

  Modem(Ppu& p, Band& band) : p_(p), band_(band) { clear(); }

  void enter() {
    lastState_ = 0xFF;
    lastStep_ = band_.step();
  }

  void palettes() {
    using namespace look;
    p_.setBgPalette(1, BLACK, m(0, GREEN), m(1, GREEN), m(2, LIME));  // the terminal
    p_.setBgPalette(2, m(1, GREY), BLACK, m(0, GREY), WHITE);         // the modem's case
    p_.setBgPalette(3, BLACK, BLACK, m(1, RED), m(2, RED));           // a light on
    p_.setBgPalette(4, BLACK, BLACK, m(0, RED), m(0, RED));           // a light off
    p_.setBgPalette(5, m(2, GREY), BLACK, m(1, GREY), WHITE);         // the AT keys
    p_.setBgPalette(6, BLACK, m(0, GREY), m(2, CYAN), WHITE);         // bits and knobs
  }

  // What is at (x, y), or -1.
  int hit(int x, int y) const {
    const int cx = x / TILE, cy = y / TILE;
    if (cy >= KNOB_ROW && cy < KNOB_ROW + 6) {
      if (cx >= 20) return LINE_ID;
      return cy < KNOB_ROW + 3 ? BAUD_ID : ENC_ID;
    }
    if (cy >= BITS_ROW && cy < BITS_ROW + 4) {
      const int byte = (cy - BITS_ROW) / 2;
      for (int i = 0; i < 8; ++i)
        if (cx >= bitX(i) && cx < bitX(i) + 2) return BIT_ID + byte * 8 + i;
      return -1;
    }
    if (cy >= KEYS_ROW && cy < KEYS_ROW + 4) {
      const int c = (cx - 1) / 6;
      return c >= 0 && c < Dialup::COMMANDS && (cx - 1) % 6 < 5 ? CMD_ID + c : -1;
    }
    return -1;
  }
  bool isKnob(int id) const { return id == BAUD_ID || id == ENC_ID; }

  // A touch on `id` going down (or dragged, for the knobs). True if the groove changed.
  bool touch(int id, int x, bool first) {
    groove::Track& tr = band_.sim.tracks[groove::NOISE];
    if (isKnob(id)) {
      int v = (x - 2 * TILE) * 255 / (17 * TILE);
      v = v < 0 ? 0 : (v > 255 ? 255 : v);
      uint8_t& k = tr.knob[id == BAUD_ID ? 0 : 1];
      if (k == v) return false;
      k = uint8_t(v);
      return true;
    }
    if (!first) return false;
    if (id >= BIT_ID && id < BIT_ID + 16) {
      uint8_t& v = tr.pattern[id - BIT_ID];
      v = uint8_t((v + 1) % 3);
      if (v) band_.preview(groove::NOISE, v);
      return true;
    }
    if (id == LINE_ID) {
      tr.sound = uint8_t((tr.sound + 1) % 3);
      return true;
    }
    if (id >= CMD_ID && id < CMD_ID + Dialup::COMMANDS) {
      const int c = id - CMD_ID;
      pressedKey_ = c, keyAge_ = 0;
      char b[32];
      if (c == Dialup::ATDT) snprintf(b, sizeof b, "ATDT%s", Dialup::NUMBER);
      else snprintf(b, sizeof b, "%s", Dialup::commandName(c));
      say(b);
      band_.modem(uint8_t(c));
      pending_ = 4;  // the line takes the command at its next block: the terminal waits for it
      if (c == Dialup::ATDT || c == Dialup::ATA) {
        const bool was = tr.mute;
        tr.mute = 0;  // let in
        return was;
      }
      if (c == Dialup::ESCAPE && band_.line().state() == Dialup::ESCAPED) say("ATO");
      return false;
    }
    return false;
  }

  void draw(int ox, uint32_t frames) {
    using namespace look;
    const groove::Track& tr = band_.sim.tracks[groove::NOISE];
    const Dialup& line = band_.line();
    const uint8_t st = tr.mute ? uint8_t(Dialup::HUNG_UP) : line.state();
    follow(tr, st);
    // the terminal
    block(p_, F, ox + 1, TERM_ROW, 28, TERM_H, 2);
    p_.fill(F, ox + 2, TERM_ROW + 1, LINE_W, LINES, cell(' ', 1));
    for (int l = 0; l < LINES; ++l) text(p_, F, ox + 2, TERM_ROW + 1 + l, lines_[(head_ + l) % LINES], 1);
    const int last = lastLine();
    if ((frames / 15) % 2) p_.put(F, ox + 2 + int(strlen(lines_[(head_ + last) % LINES])), TERM_ROW + 1 + last, cell(T::SOLID3, 1));
    // the front panel
    static const char* const LEDS[8] = {"HS", "AA", "CD", "OH", "RD", "SD", "TR", "MR"};
    const bool up = st == Dialup::ONLINE || st == Dialup::ESCAPED;
    const uint8_t send = st == Dialup::ONLINE ? line.sending() : 0;
    const bool on[8] = {tr.knob[0] >= 160,
                        st == Dialup::HUNG_UP && (frames / 30) % 2,
                        up,
                        st != Dialup::HUNG_UP,
                        (st == Dialup::HANDSHAKE || send > 40) && (frames / 2 + line.symbols()) % 3 != 0,
                        send > 100 || (st == Dialup::DIALING && (frames / 4) % 2),
                        true,
                        true};
    p_.fill(F, ox, LED_ROW, COLS, 3, cell(' ', 2));
    for (int i = 0; i < 8; ++i) {
      const int x = ox + 3 + i * 3;
      p_.put(F, x + 1, LED_ROW, cell(T::SOLID3, on[i] ? 3 : 4));
      text(p_, F, x, LED_ROW + 1, LEDS[i], 2, true);
    }
    // the knobs and the line
    char b[24];
    snprintf(b, sizeof b, "BAUD %u", unsigned(Dialup::baudOf(tr.knob[0])));
    knob(ox, KNOB_ROW, b, tr.knob[0]);
    snprintf(b, sizeof b, "ENCODING %s", Dialup::encodingName(Dialup::encodingOf(tr.knob[1])));
    knob(ox, KNOB_ROW + 3, b, tr.knob[1]);
    static const char* const LINE_NAMES[3] = {"CLEAN", "TUNED", "STATIC"};
    block(p_, F, ox + 20, KNOB_ROW, 9, 5, 5);
    p_.fill(F, ox + 21, KNOB_ROW + 1, 7, 3, cell(' ', 5));
    textCentered(p_, F, ox + 21, 7, KNOB_ROW + 1, "LINE", 5, true);
    textCentered(p_, F, ox + 21, 7, KNOB_ROW + 3, LINE_NAMES[tr.sound % 3], 5, true);
    // the packet: two bytes, the step being sent marked
    const int now = int(band_.step() % 16);
    p_.fill(F, ox, BITS_ROW, COLS, 4, cell(' ', 6));
    for (int byte = 0; byte < 2; ++byte) {
      const int y = BITS_ROW + byte * 2;
      uint8_t c = 0;
      for (int i = 0; i < 8; ++i) {
        const int s = byte * 8 + i;
        const uint8_t v = tr.pattern[s];
        c = uint8_t(c << 1 | (v ? 1 : 0));
        const uint8_t pal = 6;
        p_.put(F, ox + bitX(i), y, cell(v == 2 ? T::SOLID2 : (v ? '1' : '0'), pal));
        p_.put(F, ox + bitX(i) + 1, y, cell(v == 2 ? T::SOLID2 : ' ', pal));
        p_.put(F, ox + bitX(i), y + 1, cell(s == now ? T::RULE : ' ', pal));
      }
      snprintf(b, sizeof b, "%02X", c);
      text(p_, F, ox + 1, y, b, 6);
      const char ch[2] = {char(c >= 32 && c < 127 ? c : '.'), 0};
      text(p_, F, ox + 28, y, ch, 6);
    }
    // the AT keys
    for (int c = 0; c < Dialup::COMMANDS; ++c) {
      const bool pressed = c == pressedKey_ && keyAge_ < 6;
      block(p_, F, ox + 1 + c * 6, KEYS_ROW, 5, 4, 5, pressed);
      p_.fill(F, ox + 2 + c * 6, KEYS_ROW + 1, 3, 2, cell(' ', 5));
      textCentered(p_, F, ox + 1 + c * 6, 5, KEYS_ROW + 1 + (pressed ? 1 : 0), Dialup::commandName(c), 5, true);
    }
    if (keyAge_ < 99) ++keyAge_;
  }

  // The terminal's lines, oldest first (for the tests).
  const char* lineAt(int i) const { return lines_[(head_ + i) % LINES]; }
  int lastLine() const {
    for (int l = LINES - 1; l > 0; --l)
      if (lines_[(head_ + l) % LINES][0]) return l;
    return 0;
  }

private:
  static int bitX(int i) { return 4 + i * 3; }

  void clear() {
    memset(lines_, 0, sizeof lines_);
    head_ = 0;
    say("CELL-MODEM 33600 READY");
    say("OK");
  }
  void say(const char* s) {
    snprintf(lines_[head_], LINE_W + 1, "%.26s", s);
    head_ = (head_ + 1) % LINES;
  }

  // The session as the line goes: what the terminal prints.
  void follow(const groove::Track& tr, uint8_t st) {
    if (pending_) --pending_;
    else if (st != lastState_) {
      char b[32];
      static const int BITS[Dialup::ENCODINGS] = {1, 2, 4, 7};
      switch (st) {
        case Dialup::DIALING: say("DIALING..."); break;
        case Dialup::HANDSHAKE:
          say(lastState_ == Dialup::DIALING ? "RINGING... CARRIER" : (band_.line().scriptStep() >= Dialup::TRAIN_FROM ? "RETRAINING" : "CARRIER 2100"));
          break;
        case Dialup::ONLINE:
          snprintf(b, sizeof b, "CONNECT %u/%s", unsigned(Dialup::baudOf(tr.knob[0]) * BITS[Dialup::encodingOf(tr.knob[1])]),
                   Dialup::encodingName(Dialup::encodingOf(tr.knob[1])));
          if (lastState_ != Dialup::ESCAPED) say(b), say("WELCOME TO CELL BBS");
          break;
        case Dialup::ESCAPED: say("OK"); break;
        default:
          if (lastState_ != 0xFF) say("NO CARRIER");
          break;
      }
      lastState_ = st;
    }
    const uint32_t step = band_.step();
    if (step == lastStep_) return;
    lastStep_ = step;
    if (st != Dialup::ONLINE) return;
    const uint8_t v = tr.pattern[step % 16];
    if (!v) return;
    static const char* const BBS[] = {"[M]SG [F]ILES [D]OORS",  "LAST CALLER: MATE",  "DOWNLOADING TUNE.MOD", "ZMODEM 00%",
                                      "NEW MAIL FROM DR ACID", "SYSOP IS IN THE LAB", "ANSI ON  ECHO OFF",   "QUOTE OF THE DAY: BEEP"};
    char b[LINE_W + 1];
    if (v == 2) {
      snprintf(b, sizeof b, "%.26s", BBS[(seq_++) % (sizeof BBS / sizeof *BBS)]);
      if (b[0] == 'Z') snprintf(b, sizeof b, "ZMODEM %02u%%", unsigned((seq_ * 13) % 100));
    } else {
      uint32_t r = band_.line().symbols() * 2654435761u + step;
      int n = 0;
      for (int i = 0; i < 8 && n < LINE_W - 2; ++i, r = r * 1103515245u + 12345u) n += snprintf(b + n, sizeof b - size_t(n), "%02X ", unsigned(r >> 24));
    }
    if (tr.sound == Dialup::STATIC)  // a bad line garbles what it carries
      for (char* c = b; *c; ++c)
        if (((step * 31 + uint32_t(c - b) * 7) % 11) == 0) *c = '~';
    say(b);
  }

  void knob(int ox, int y, const char* name, uint8_t v) {
    using namespace look;
    p_.fill(F, ox, y, 20, 3, cell(' ', 6));
    text(p_, F, ox + 1, y, name, 6);
    p_.fill(F, ox + 2, y + 1, 17, 1, cell(T::RULE, 6));
    p_.put(F, ox + 2 + v * 16 / 255, y + 1, cell(T::SOLID3, 6));
  }

  Ppu& p_;
  Band& band_;
  char lines_[LINES][LINE_W + 1];
  int head_ = 0, pressedKey_ = -1, keyAge_ = 99, pending_ = 0;
  uint8_t lastState_ = 0xFF;
  uint32_t lastStep_ = 0, seq_ = 0;
};

}  // namespace cellphone
