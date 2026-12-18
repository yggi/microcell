#pragma once
// cell-phone's shell on the picture chip: the home screen as the mixer, a screen for each app,
// Options (what every app shares) and About (the budget, and the way into the hardware test).
// Every frame it draws the current screen whole into the layers; the picture chip pushes only
// the cells that changed, so drawing stays simple and the panel sees little. A change of screen
// is a tile wipe out to the backdrop, the palettes changed while nothing shows them, and a wipe
// in. Every press gets an answer at once: a ring at the finger, the block it hit sunk into its
// shadow. Pure: the handset and the desktop tool (tools/render_screens.cpp) run the same code.
//
// It opens on a start screen (push it to continue). Every touch, hold and release makes a sound in
// the key. An app left alone for a minute fades out and closes, so a phone nobody touches goes
// quiet; touching it (its card or its screen) opens it again. Holding a screen's view-only part
// (its crackable area: the phone's LCD, home's top block) breaks the glass there: a crack, which
// is an effect on the mix (glitch.h) for as long as it stays, with the finger dragged around it
// shifting the effect while liquid crystal oozes out. Two cracks at most; lifting the finger
// closes a crack partly, holding it again opens it wider; FIX mends them. One line of tips
// above the button bar says what a screen does.
//
// Each app is a game or a gadget first, its music what it leaves behind (the phone dials numbers;
// its bassline is the numbers; the lab's drums are what its machine does, lab.h). Until the other
// apps' own screens exist (steps 4 to 6 of docs/cell-phone.md), each one's screen is its track's
// editor: the 16 steps on lanes, the three sounds, the level, mute, demo and clear.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>

#include <cmath>

#include <microcell/ui/curves.h>

#include "../band.h"
#include "arcade.h"
#include "dots.h"
#include "lab.h"
#include "look.h"
#include "dance.h"
#include "jets.h"
#include "modem.h"
#include "office.h"

namespace cellphone {

using namespace look;

// What the shell asks of the handset.
class Host {
public:
  virtual ~Host() = default;
  virtual bool loadSim(int slot, groove::Sim& out) = 0;     // false: never saved to (its preset then)
  virtual bool saveSim(int slot, const groove::Sim& s) = 0;
  virtual void keep(const groove::Sim& s, int slot) = 0;    // after an edit settles (the handset keeps the slot only)
  virtual void runTest() = 0;                               // the hardware test (restarts into it)
  virtual int load() = 0;                                   // the audio task's share of its core, 0..100
  virtual int loadPeak() { return load(); }
  virtual const char* about(int line) { (void)line; return nullptr; }  // About's lines, until nullptr
};

class Shell {
public:
  static constexpr int START = -2, HOME = -1, OPTIONS = 8, ABOUT = 9, CALL = 10;  // the apps are 0..6, their tracks
  static constexpr uint32_t LONG_MS = 500, REPEAT_MS = 90, KEEP_MS = 3000;
  static constexpr uint32_t CRACK_MS = 600;   // a hold this long, the finger still, breaks the screen
  static constexpr int STILL_PX = 8;
  static constexpr uint32_t OPEN_MS = 60000;  // an app untouched this long fades out and closes
  static constexpr uint32_t DOZE_GAP_MS = 12000;  // and never two at once: the next one this much later
  static constexpr uint32_t REOPEN_MS = 250;  // a hold this long on a crack opens it again
  static constexpr int REACH_PX = 40;         // a hold this near a crack is on it
  static constexpr int CRACKS = 2, DROPS = 11;
  static constexpr uint8_t CRACK_SPRITE = 8;  // each crack: 16 sprites from here (impact, arms, drops)
  static constexpr int WIPE_FRAMES = 4;
  static constexpr int TIP_ROW = BAR_ROW - 1;

  Shell(Ppu& p, tiles::Chr& chr, Band& band, Host& host) : p_(p), chr_(chr), band_(band), host_(host) {}

  void begin(int slot) {
    slot_ = slot;
    p_.reset();
    for (uint8_t b = 0; b < BANKS; ++b) p_.setBank(b, chr_.bank[b]);
    basePalettes(p_);
    p_.setSpritePalette(6, 0, m(0, VIOLET), m(2, CYAN), m(2, MAGENTA));  // liquid crystal (cycled)
    p_.setSpritePalette(7, 0, BLACK, m(1, GREY), WHITE);                 // the cracks
    inkTitle();
    bindPanels();
    band_.glitch.clear();
    band_.silence();  // silent until pushed
    screen_ = START;
    palettesFor(screen_);
    backdrop(p_, 0);
    draw(0);
  }

  int screen() const { return screen_; }
  int slot() const { return slot_; }

  // BOOT, or the home key: back to the mixer.
  void home() {
    if (screen_ != HOME && screen_ != START) go(HOME);
  }
  int cracks() const {
    int n = 0;
    for (const Crack& c : crack_) n += c.on;
    return n;
  }
  Arcade& arcade() { return arcade_; }  // for the tests and the walk
  Modem& modem() { return modem_; }
  Dance& dance() { return dance_; }
  Jets& jets() { return jets_; }
  bool open(int t) const { return t >= 0 && t < Band::TRACKS && openUntil(t); }

  // The finger: down (with where) or up. Call on every read.
  void touch(bool down, int x, int y, uint32_t ms) {
    if (down && !down_) {
      down_ = true, downMs_ = ms, lastRepeat_ = ms;
      tx_ = x, ty_ = y, startX_ = x, startY_ = y;
      dragged_ = longDone_ = false;
      cracking_ = -1;
      ringAge_ = 0, ringX_ = x, ringY_ = y;
      pressed_ = wipe_ ? NONE_HIT : hit(x, y);
      wake(trackOf(pressed_), ms);
      if (kindOf(pressed_) == K_KEY) keyDown(indexOf(pressed_), ms);  // the key's note is its sound
      else band_.touchSound(Band::DOWN, uint8_t(y * 255 / SCREEN_H));
      if (kindOf(pressed_) == K_WHEEL) startContrast_ = contrast_;
      if (kindOf(pressed_) == K_PAD) padAt(indexOf(pressed_), x, y, ms);
      if (kindOf(pressed_) == K_LAB) lab_.touchedAt(x);
      if (kindOf(pressed_) == K_LAB && lab_.slide(indexOf(pressed_), y, ms)) edited(ms);
      if (kindOf(pressed_) == K_DPAD) dpad(indexOf(pressed_), ms);
      if (kindOf(pressed_) == K_OFFICE && office_.touch(indexOf(pressed_), x, true)) edited(ms);
      if (kindOf(pressed_) == K_MODEM && modem_.touch(indexOf(pressed_), x, true)) edited(ms);
      if (kindOf(pressed_) == K_DANCE && dance_.touch(indexOf(pressed_), x, true, ms)) edited(ms);
      if (kindOf(pressed_) == K_JETS && jets_.touch(indexOf(pressed_), x, y, true)) edited(ms);
      const int t = trackOf(pressed_);
      startLevel_ = t >= 0 && t < Band::TRACKS ? band_.sim.tracks[t].level : 0;
      if (kindOf(pressed_) == K_LEVEL) setLevelAt(x, ms);
    } else if (down) {
      tx_ = x, ty_ = y;
      if (cracking_ >= 0) {
        squeeze(cracking_, x, y);
      } else if (kindOf(pressed_) == K_CARD && trackOf(pressed_) >= 0) {
        const int dy = startY_ - y;
        if (!dragged_ && (dy > 10 || dy < -10)) dragged_ = true;
        if (dragged_ && !longDone_) {
          int v = startLevel_ + dy / 2;
          v = v < 0 ? 0 : (v > 64 ? 64 : v);
          band_.sim.tracks[trackOf(pressed_)].level = uint8_t(v);
          edited(ms);
        }
      } else if (kindOf(pressed_) == K_OFFICE) {  // the knobs follow the finger
        if (office_.touch(indexOf(pressed_), x, false)) edited(ms);
        if (indexOf(pressed_) == Office::PAPER_ID || indexOf(pressed_) == Office::INK_ID) dragged_ = true;
      } else if (kindOf(pressed_) == K_MODEM && modem_.isKnob(indexOf(pressed_))) {
        if (modem_.touch(indexOf(pressed_), x, false)) edited(ms);
        dragged_ = true;
      } else if (kindOf(pressed_) == K_DANCE && indexOf(pressed_) >= Dance::LIGHTS_ID) {
        if (dance_.touch(indexOf(pressed_), x, false, ms)) edited(ms);
        dragged_ = true;
      } else if (kindOf(pressed_) == K_JETS && indexOf(pressed_) != Jets::HANGAR_ID) {
        if (jets_.touch(indexOf(pressed_), x, y, false)) edited(ms);
        dragged_ = true;
      } else if (kindOf(pressed_) == K_TOP) {  // pulled down from the status bar: Options
        if (!dragged_ && y - startY_ > 24) dragged_ = true, openOptions();
      } else if (kindOf(pressed_) == K_LEVEL) {
        setLevelAt(x, ms);
      } else if (kindOf(pressed_) == K_DPAD && indexOf(pressed_) < 4) {  // the thumb rolls round the pad
        const int d = Arcade::padAt(x, y);
        if (d >= 0 && d < 4 && d != indexOf(pressed_)) pressed_ = id(K_DPAD, d), dpad(d, ms);
        dragged_ = true;
      } else if (kindOf(pressed_) == K_LAB && indexOf(pressed_) >= Lab::COIL_ID && indexOf(pressed_) < Lab::COIL_ID + 2) {
        if (lab_.slide(indexOf(pressed_), y, ms)) edited(ms);
        dragged_ = true;
      } else if (kindOf(pressed_) == K_PAD) {
        padAt(indexOf(pressed_), x, y, ms);
        dragged_ = true;
      } else if (kindOf(pressed_) == K_WHEEL) {  // the contrast wheel, turned
        int v = startContrast_ + (startY_ - y) / 12;
        contrast_ = v < 0 ? 0 : (v > 4 ? 4 : v);
        dragged_ = true;
        lcdContrast();
      }
    } else if (down_) {
      down_ = false;
      band_.touchSound(Band::UP, uint8_t(ty_ * 255 / SCREEN_H));
      arcade_.steer(Arcade::NONE), arcade_.heldPad(-1), arcade_.pressAct(false);
      jets_.lift();
      if (screen_ == START && !wipe_) {
        for (int t = 0; t < Band::TRACKS; ++t) wake(t, ms);
        go(HOME);
      } else if (!dragged_ && !longDone_ && cracking_ < 0 && pressed_ != NONE_HIT && hit(tx_, ty_) == pressed_) {
        tap(pressed_, ms);
      }
      cracking_ = -1;  // the crack closes partly (drawCracks)
      pressed_ = NONE_HIT;
    }
  }

  // A frame (about 30 a second): time-driven things, then the screen drawn.
  void frame(uint32_t ms) {
    ++frames_;
    now_ = ms;
    const bool still = (tx_ - startX_) * (tx_ - startX_) + (ty_ - startY_) * (ty_ - startY_) <= STILL_PX * STILL_PX;
    if (down_ && cracking_ < 0 && !longDone_ && still && !wipe_ && kindOf(pressed_) == K_SCREEN) {
      const int near = nearestCrack(startX_, startY_);
      if (near >= 0 && ms - downMs_ >= REOPEN_MS) reopen(near);
      else if (near < 0 && ms - downMs_ >= CRACK_MS) breakScreen(startX_, startY_);
    }
    if (down_ && kindOf(pressed_) == K_KEY && !longDone_ && still && ms - downMs_ >= LONG_MS) {
      longDone_ = true;
      speedDial(indexOf(pressed_), ms);
    }
    if (down_ && kindOf(pressed_) == K_LAB && indexOf(pressed_) < Lab::SPOTS && !longDone_ && still && ms - downMs_ >= LONG_MS) {
      longDone_ = true;  // a part held down breaks
      lab_.hold(indexOf(pressed_), ms);
    }
    if (down_ && repeats(pressed_) && ms - downMs_ >= LONG_MS && ms - lastRepeat_ >= REPEAT_MS) {
      lastRepeat_ = ms;
      tap(pressed_, ms);
    }
    if (keepPending_ && ms - editedMs_ >= KEEP_MS) keepPending_ = false, host_.keep(band_.sim, slot_);
    if (ringAge_ < 99) ++ringAge_;
    touchRing(p_, 0, ringX_, ringY_, down_ ? 0 : ringAge_);
    if (screen_ != START)  // apps left alone doze off one at a time, DOZE_GAP_MS apart
      for (int t = 0; t < Band::TRACKS; ++t) {
        const bool want = openUntil(t);
        if (want || !band_.isOpen(t)) band_.setOpen(t, want);
        else if (ms - lastDoze_ >= DOZE_GAP_MS) band_.setOpen(t, false), lastDoze_ = ms;
      }
    calls(ms);
    const int shown = wipe_ ? next_ : screen_;  // an app's screen plays it in front; home is the mixer
    band_.focus(shown >= 0 && shown < Band::TRACKS ? shown : -1);
    drawCracks();
    if (whiteout_ > 0) p_.setFade(int8_t(--whiteout_ ? 3 : 0));
    if (wipe_) stepWipe();
    else draw(0);
    const int shake = screen_ == groove::DRUMS && !wipe_ ? lab_.shake() : 0;
    if (shake || shaken_) p_.scroll(B, int16_t(shake), 0), shaken_ = shake != 0;  // a kicked machine shakes the room
    if (screen_ != START) statusBar(p_, chr_, 0, status());
  }

private:
  // --- hit targets: a kind and an index ---
  enum Kind : int { K_NONE = 0, K_CARD, K_SOFT, K_STEP, K_SOUND, K_LEVEL, K_MUTE, K_DEMO, K_CLEAR, K_ROW, K_MINUS, K_PLUS, K_TEST, K_KEY, K_WHEEL, K_PAGE, K_PAD, K_SCREEN, K_LAB, K_DPAD, K_TOP, K_OFFICE, K_MODEM, K_DANCE, K_JETS, K_CALL };
  static constexpr int NONE_HIT = 0;
  static constexpr int id(Kind k, int i) { return (int(k) << 8) | (i & 0xFF); }
  static Kind kindOf(int h) { return Kind(h >> 8); }
  static int indexOf(int h) { return h & 0xFF; }
  int trackOf(int h) const {
    if (kindOf(h) == K_CARD) return indexOf(h) < Band::TRACKS ? indexOf(h) : -1;
    return screen_ >= 0 && screen_ < Band::TRACKS ? screen_ : -1;
  }
  // An app touched: open, for another minute.
  void wake(int t, uint32_t ms) {
    if (t < 0 || t >= Band::TRACKS) return;
    touchedAt_[t] = ms, touched_[t] = true;
    band_.setOpen(t, true);
  }
  bool openUntil(int t) const { return touched_[t] && now_ - touchedAt_[t] < OPEN_MS; }
  bool repeats(int h) const { return kindOf(h) == K_MINUS || kindOf(h) == K_PLUS; }

  // The home grid's card i: its top left cell.
  static int cardX(int i) { return 1 + (i % 3) * 10; }
  static int cardY(int i) { return 6 + (i / 3) * 10; }
  // An app screen's step i: its column. Lane l: its row.
  static int stepX(int i) { return 7 + i + i / 4; }
  static int laneY(int l) { return 8 + l * 2; }

  int hit(int x, int y) const {
    const int cx = x / TILE, cy = y / TILE;
    if (cy >= BAR_ROW) return id(K_SOFT, barButton(x));
    if (cy < 2 && screen_ != START) return id(K_TOP, 0);  // the status bar: Options
    if (inCrackArea(x, y)) return id(K_SCREEN, 0);
    switch (screen_) {
      case START:
        return NONE_HIT;
      case HOME:
        for (int i = 0; i < APP_COUNT; ++i)
          if (cx >= cardX(i) && cx < cardX(i) + 9 && cy >= cardY(i) && cy < cardY(i) + 10) return id(K_CARD, i);
        return NONE_HIT;
      case OPTIONS: {
        if (cy < 6 || cy > 33) return NONE_HIT;
        const int row = (cy - 6) / 3;
        if (row != row_ || row == ROW_ABOUT) return id(K_ROW, row);
        return id(x < SCREEN_W / 2 ? K_MINUS : K_PLUS, row);
      }
      case CALL:
        if (cy >= CALL_BTN_ROW && cy < CALL_BTN_ROW + 10 && cx >= 2 && cx < 28 && (cy - CALL_BTN_ROW) % 5 < 4)
          return id(K_CALL, ((cy - CALL_BTN_ROW) / 5) * 2 + (cx >= 15 ? 1 : 0));
        return NONE_HIT;
      case ABOUT:
        if (cy >= 31 && cy < 35 && cx >= 7 && cx < 23) return id(K_TEST, 0);
        return NONE_HIT;
      case groove::BASS:
        return phoneHit(cx, cy);
      case groove::DRUMS: {
        const int l = lab_.hit(x, y);
        return l < 0 ? NONE_HIT : id(K_LAB, l);
      }
      case groove::CHORDS: {
        const int d = Arcade::padAt(x, y);
        return d < 0 ? NONE_HIT : id(K_DPAD, d);
      }
      case groove::OFFICE: {
        const int o = office_.hit(x, y);
        return o < 0 ? NONE_HIT : id(K_OFFICE, o);
      }
      case groove::ARPS: {
        const int o = jets_.hit(x, y);
        return o < 0 ? NONE_HIT : id(K_JETS, o);
      }
      case groove::MELODY: {
        const int o = dance_.hit(x, y);
        return o < 0 ? NONE_HIT : id(K_DANCE, o);
      }
      case groove::NOISE: {
        const int o = modem_.hit(x, y);
        return o < 0 ? NONE_HIT : id(K_MODEM, o);
      }
      default: {
        const int lanes = laneCount(groove::Role(screen_));
        if (cy >= 7 && cy < laneY(lanes) && cx >= stepX(0) - 1) {
          const int lane = (cy - 7) / 2;
          for (int i = 0; i < 16; ++i)
            if (cx == stepX(i)) return id(K_STEP, lane * 16 + i);
          return NONE_HIT;
        }
        if (cy >= 25 && cy < 29) return id(K_SOUND, cx / 10);
        if (cy >= 30 && cy < 33) return cx >= 22 ? id(K_MUTE, 0) : (cx >= 1 ? id(K_LEVEL, 0) : NONE_HIT);
        if (cy >= 33 && cy < 36) return id(cx < 15 ? K_DEMO : K_CLEAR, 0);
        return NONE_HIT;
      }
    }
  }

  void tap(int h, uint32_t ms) {
    const int i = indexOf(h);
    groove::Sim& sim = band_.sim;
    switch (kindOf(h)) {
      case K_SOFT:
        if (i == 1 && cracks()) fix();
        else if (i == 1 && screen_ != HOME) go(HOME);
        else if (i == 0 && screen_ == CALL) go(callFrom_);  // IGNORE: it rings out
        else if (i == 0 && screen_ != HOME) go(screen_ == ABOUT ? OPTIONS : (screen_ == OPTIONS ? optionsFrom_ : HOME));
        else if (i == 2 && screen_ == OPTIONS && row_ == ROW_CALLS) ringNow(ms);
        else if (i == 2 && screen_ == OPTIONS) loaded_ = 0, saved_ = host_.saveSim(slot_, sim) ? 45 : -45;
        else if (i == 2 && screen_ == HOME) goToSleep();
        else if (i == 2 && screen_ == groove::BASS) call(ms);
        return;
      case K_PAGE:
        if (i == 0) phonePage_ ^= 1, storing_ = false, phonePalettes();
        else if (phonePage_ == 0 && i == 1) storing_ = !storing_;
        else if (phonePage_ == 0 && i == 2) clearKey(ms);
        return;
      case K_CARD:
        wake(i, ms);
        go(i);
        return;
      case K_LAB:
        if (lab_.tap(i, ms)) edited(ms);
        return;
      case K_CALL:
        if (band_.call() == Band::RINGING && picked_ < 0) picked_ = i, band_.pickUp(Band::Call(Band::ANSWER + i));
        return;
      case K_DPAD:  // handled on the touch itself
      case K_OFFICE:
      case K_MODEM:
      case K_DANCE:
      case K_JETS:
        return;
      case K_TOP:  // the status bar tapped: Options, or back from it
        openOptions();
        return;
      case K_STEP: {
        const int t = screen_, lane = i / 16, s = i % 16;
        uint8_t& v = sim.tracks[t].pattern[s];
        const uint8_t want = laneValue(groove::Role(t), lane);
        if (t == groove::DRUMS) v ^= want;
        else v = (v & 0x7F) == want ? 0 : want;
        edited(ms);
        return;
      }
      case K_SOUND:
        sim.tracks[screen_].sound = uint8_t(i % 3);
        edited(ms);
        return;
      case K_MUTE:
        sim.tracks[screen_].mute ^= 1;
        edited(ms);
        return;
      case K_DEMO:
        groove::demoPattern(groove::Role(screen_), sim.tracks[screen_].pattern);
        edited(ms);
        return;
      case K_CLEAR:
        memset(sim.tracks[screen_].pattern, 0, 16);
        edited(ms);
        return;
      case K_ROW:
        if (i == ROW_ABOUT) go(ABOUT);
        else row_ = i;
        return;
      case K_MINUS:
      case K_PLUS:
        change(i, kindOf(h) == K_PLUS ? 1 : -1, ms);
        return;
      case K_TEST:
        host_.runTest();
        return;
      case K_KEY:  // acted on as it went down
        return;
      default:
        return;
    }
  }

  void setLevelAt(int x, uint32_t ms) {
    int v = (x - 2 * TILE) * 64 / (19 * TILE);
    v = v < 0 ? 0 : (v > 64 ? 64 : v);
    band_.sim.tracks[screen_].level = uint8_t(v);
    edited(ms);
  }

  void edited(uint32_t ms) { keepPending_ = true, editedMs_ = ms; }

  // --- Options: the shared settings ---
  enum Row { ROW_TEMPO = 0, ROW_SWING, ROW_KEY, ROW_SCALE, ROW_CHORDS, ROW_VOLUME, ROW_CALLS, ROW_SIM, ROW_ABOUT, ROW_COUNT };
  static constexpr uint8_t VOLUMES[12] = {1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64};

  void change(int row, int d, uint32_t ms) {
    groove::Settings& s = band_.sim.settings;
    auto wrap = [](int v, int n) { return uint8_t(((v % n) + n) % n); };
    switch (row) {
      case ROW_TEMPO: s.bpm = uint8_t(s.bpm + d); break;
      case ROW_SWING: s.swing = uint8_t(s.swing + d); break;
      case ROW_KEY: s.key = wrap(s.key + d, 12); break;
      case ROW_SCALE: s.scale = wrap(s.scale + d, groove::SCALE_COUNT); break;
      case ROW_CHORDS:
        s.loopPreset = wrap(s.loopPreset + d, groove::LOOP_COUNT);
        s.loop = groove::LOOPS[s.loopPreset].loop;
        break;
      case ROW_VOLUME: {
        int k = 0;
        while (k < 11 && VOLUMES[k] < s.volume) ++k;
        k += d;
        s.volume = VOLUMES[k < 0 ? 0 : (k > 11 ? 11 : k)];
        break;
      }
      case ROW_CALLS: s.calls = wrap(s.calls + d, 3); break;
      case ROW_SIM: {
        slot_ = wrap(slot_ + d, groove::SIM_SLOTS);
        groove::Sim sim;
        saved_ = 0;
        if (!host_.loadSim(slot_, sim)) sim = groove::presetSim(slot_);  // never saved to: the groove it came with
        band_.load(sim), loaded_ = 45;
        break;
      }
      default: return;
    }
    s.clamp();
    edited(ms);
  }

  // The arcade's pad touched: a way to steer (0-3) or the action button (4).
  void dpad(int d, uint32_t ms) {
    if (d == Arcade::ACT) {
      arcade_.pressAct(true);
      if (arcade_.act(ms)) edited(ms);
    } else {
      arcade_.steer(Arcade::Dir(d)), arcade_.heldPad(d);
    }
  }

  // Options from anywhere (the status bar tapped or pulled down); again, back where it came from.
  void openOptions() {
    if (screen_ == OPTIONS || screen_ == ABOUT) return go(optionsFrom_);
    optionsFrom_ = screen_;
    go(OPTIONS);
  }

  // --- screens ---
  void palettesFor(int screen) {
    spritePalettes(p_);
    if (screen != START) memphis(p_, BAR_PAL, OPTIONS_LOOK.face, OPTIONS_LOOK.accent);  // the bar
    if (screen == START) {
      p_.setBgPalette(6, BLACK, m(1, GREY), m(2, ORANGE), WHITE);  // the phone
      p_.setBgPalette(7, BLACK, m(0, VIOLET), BLACK, WHITE);       // PUSH SCREEN, blinking
    } else if (screen == HOME) {
      for (int i = 0; i < APP_COUNT; ++i) memphis(p_, uint8_t(1 + i), APPS[i].face, APPS[i].accent);
    } else if (screen == OPTIONS || screen == ABOUT) {
      memphis(p_, 1, m(2, MAGENTA), m(2, AMBER));                     // the row being changed
      p_.setBgPalette(2, BLACK, m(0, GREY), m(2, CYAN), WHITE);       // sliders
      p_.setBgPalette(3, BLACK, m(0, CYAN), m(1, CYAN), m(2, CYAN));  // values
      p_.setBgPalette(4, BLACK, m(0, LIME), m(1, LIME), m(2, LIME));  // the volume
      memphis(p_, 5, m(2, AMBER), m(2, MAGENTA));                     // the title block
      memphis(p_, 6, m(2, LIME), m(2, MAGENTA));                      // the test button
    } else if (screen == CALL) {
      memphis(p_, 1, m(2, LIME), m(2, CYAN));      // ANSWER
      memphis(p_, 2, m(2, RED), m(2, AMBER));      // DROP
      memphis(p_, 3, m(2, CYAN), m(2, MAGENTA));   // SPEAKER
      memphis(p_, 4, m(2, AMBER), m(2, VIOLET));   // MAILBOX
      memphis(p_, 5, m(2, MAGENTA), m(2, AMBER));  // the title block
      memphis(p_, 6, m(2, ORANGE), m(2, CYAN));    // the handset
    } else if (screen == groove::BASS) {
      phonePalettes();
    } else if (screen == groove::DRUMS) {
      lab_.palettes();
    } else if (screen == groove::CHORDS) {
      arcade_.palettes();
    } else if (screen == groove::OFFICE) {
      office_.palettes();
    } else if (screen == groove::NOISE) {
      modem_.palettes();
    } else if (screen == groove::MELODY) {
      dance_.palettes();
    } else if (screen == groove::ARPS) {
      jets_.palettes();
    } else {
      const App& a = APPS[screen];
      memphis(p_, 1, a.face, a.accent);
      p_.setBgPalette(2, BLACK, m(0, VIOLET), a.accent, a.face);      // lanes: off, rim, now, on
      memphis(p_, 3, m(2, MAGENTA), m(2, AMBER));                     // a sound chosen
      memphis(p_, 4, m(0, VIOLET), m(2, CYAN));                       // sounds, buttons
      p_.setBgPalette(5, BLACK, m(0, LIME), m(1, LIME), m(2, LIME));  // the level
      memphis(p_, 6, m(2, RED), m(2, AMBER));                         // muted
    }
  }

  // The phone's palettes: the keys' (NUMBER) or the pads' (DIALTONE) in 1-3, the LCD's in 5.
  void phonePalettes() {
    if (phonePage_ == 0) {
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

  void draw(int ox) { drawScreen(screen_, ox); }

  void drawScreen(int screen, int ox) {
    switch (screen) {
      case START: drawStart(ox); break;
      case HOME: drawHome(ox); break;
      case groove::BASS: drawPhone(ox); break;
      case groove::DRUMS:
        lab_.draw(ox, frames_, now_);
        keys(ox, "BACK", "");
        break;
      case groove::CHORDS:
        if (arcade_.draw(ox, frames_, now_)) edited(now_);
        keys(ox, "BACK", "");
        break;
      case groove::OFFICE:
        office_.draw(ox, frames_);
        keys(ox, "BACK", "");
        break;
      case groove::MELODY:
        if (ox == 0 && dance_.frame(now_)) edited(now_);
        if (dance_.caught())  // the crowd keeps the band going
          for (int t = 0; t < Band::TRACKS; ++t)
            if (openUntil(t)) touchedAt_[t] = now_;
        dance_.draw(ox, frames_, now_);
        keys(ox, "BACK", "");
        break;
      case groove::ARPS:
        if (ox == 0 && jets_.frame(now_)) edited(now_);
        jets_.draw(ox, frames_);
        keys(ox, "BACK", "");
        break;
      case groove::NOISE:
        modem_.draw(ox, frames_);
        keys(ox, "BACK", "");
        break;
      case OPTIONS: drawOptions(ox); break;
      case ABOUT: drawAbout(ox); break;
      case CALL: drawCall(ox); break;
      default: drawApp(screen, ox); break;
    }
  }

  bool isPressed(int h) const { return down_ && pressed_ == h && !dragged_; }

  void drawHome(int ox) {
    const groove::Settings& s = band_.sim.settings;
    block(p_, F, ox + 1, 2, 28, 4, 0);
    char b[24];
    snprintf(b, sizeof b, "SIM %d", slot_ + 1);
    text(p_, F, ox + 2, 3, b, 0);
    p_.fill(F, ox + 8, 3, 20, 1, cell(' ', 0));
    const bool edited = memcmp(&s.loop, &groove::LOOPS[s.loopPreset].loop, sizeof s.loop) != 0;
    textRight(p_, F, ox + 27, 3, edited ? "MY LOOP" : groove::LOOPS[s.loopPreset].name, 0);
    const int now = int((band_.step() / 16) % groove::LOOP_BARS);
    p_.fill(F, ox + 2, 4, 26, 1, cell(' ', 0));
    for (int i = 0; i < groove::LOOP_BARS; ++i) {
      const int x = ox + 3 + i * 6;
      p_.put(F, x - 1, 4, cell(i == now ? T::ARROW_R : ' ', 0));
      groove::chordName(s, s.loop.bar[i], b);
      text(p_, F, x, 4, b, 0);
    }
    for (int i = 0; i < GRID; ++i) {
      const int cx = ox + cardX(i), cy = cardY(i);
      if (i >= APP_COUNT) {  // room for an app to come
        mc::ppu::frame(p_, F, cx, cy, 9, 10, T::CARD, 0);
        textCentered(p_, F, cx, 9, cy + 4, "+", 0);
        continue;
      }
      const uint8_t pal = uint8_t(1 + i);  // the office's 7 is the bar's on home: its card keeps its colours
      const bool track = i < Band::TRACKS;
      const bool muted = track && band_.sim.tracks[i].mute;
      const bool asleep = track && band_.closed(i);
      // palette effects, no redraw: the face flashes on its notes, darkens as the app fades out,
      // greys when it is muted or closed
      uint8_t face = APPS[i].face;
      if (muted || asleep) face = m(0, GREY);
      else if (track && band_.life(i) < Band::LIFE) face = uint8_t((face & 0x0F) | (band_.life(i) * 3 / Band::LIFE) << 4);
      else if (track) {
        const int t = i % Band::TRACKS;
        if (uint8_t(band_.hits(t) - seenHits_[t]) != 0) flash_[t] = 2;
        if (flash_[t]) --flash_[t], face = uint8_t((face & 0x0F) | 0x30);
      }
      if (track) seenHits_[i % Band::TRACKS] = band_.hits(i);
      if (pal != BAR_PAL) memphis(p_, pal, face, APPS[i].accent);
      block(p_, F, cx, cy, 9, 10, pal, isPressed(id(K_CARD, i)) || (down_ && pressed_ == id(K_CARD, i) && dragged_));
      mc::ppu::block(p_, F, cx + 3, cy + 2, 3, 3, T::icon(i), pal);
      textCentered(p_, F, cx, 9, cy + 6, APPS[i].name, pal, true);
      p_.fill(F, cx + 1, cy + 8, 7, 1, cell(' ', pal));
      if (asleep) textCentered(p_, F, cx, 9, cy + 8, "Z Z Z", pal, true);
      else if (muted) textCentered(p_, F, cx, 9, cy + 8, "MUTE", pal, true);
      else if (track) meter(p_, F, cx + 1, cy + 8, 7, band_.sim.tracks[i].level * 56 / 64, T::METER, pal);
    }
    keys(ox, "", band_.sleeping() ? "ZZZ" : "SLEEP");
  }

  static const char* laneName(groove::Role r, int lane) {
    static const char* const DRUMS[4] = {"KICK", "SNARE", "HAT", "ZAP"};
    static const char* const BASS[8] = {"8", "7", "6", "5", "4", "3", "2", "ROOT"};
    static const char* const MEL[4] = {"TOP", "5TH", "3RD", "ROOT"};
    switch (r) {
      case groove::DRUMS: return DRUMS[lane];
      case groove::BASS: return BASS[lane];
      case groove::MELODY: return MEL[lane];
      case groove::CHORDS: return lane ? "HOLD" : "HIT";
      case groove::NOISE: return lane ? "BURST" : "LONG";
      default: return "ARP";
    }
  }
  static int laneCount(groove::Role r) {
    static const uint8_t N[groove::ROLE_COUNT] = {8, 2, 4, 4, 1, 2};
    return N[r];
  }
  // The step value lane `lane` stands for (top lane first).
  static uint8_t laneValue(groove::Role r, int lane) {
    switch (r) {
      case groove::DRUMS: return uint8_t(1 << lane);
      case groove::BASS: return uint8_t(8 - lane);
      case groove::MELODY: return uint8_t(4 - lane);
      case groove::CHORDS: return uint8_t(lane ? 2 : 1);
      case groove::NOISE: return uint8_t(lane ? 1 : 2);
      default: return 1;
    }
  }

  void drawApp(int t, int ox) {
    const groove::Role r = groove::Role(t);
    const groove::Track& tr = band_.sim.tracks[t];
    block(p_, F, ox + 1, 2, 28, 5, 1);
    mc::ppu::block(p_, F, ox + 2, 3, 3, 3, T::icon(t), 1);
    p_.fill(F, ox + 5, 3, 22, 3, cell(' ', 1));
    text(p_, F, ox + 6, 3, APPS[t].name, 1, true);
    text(p_, F, ox + 6, 5, soundName(r, tr.sound), 1, true);
    textRight(p_, F, ox + 27, 3, groove::ROLE_NAMES[r], 1, true);
    // the lanes
    const int lanes = laneCount(r), now = int(band_.step() % 16);
    p_.fill(F, ox, 7, COLS, 18, 0);
    block(p_, F, ox + 1, 7, 28, 2 * lanes + 1, 0);
    for (int l = 0; l < lanes; ++l) {
      const int y = laneY(l);
      p_.fill(F, ox + 2, y, 26, 1, cell(' ', 0));
      text(p_, F, ox + 2, y, laneName(r, l), 0);
      const uint8_t want = laneValue(r, l);
      for (int i = 0; i < 16; ++i) {
        const uint8_t v = tr.pattern[i];
        const bool on = r == groove::DRUMS ? (v & want) != 0 : (v & 0x7F) == want;
        const uint16_t tile = on ? (i == now ? T::STEP_ACCENT : T::STEP_ON) : (i == now ? T::STEP_NOW : T::STEP_OFF);
        p_.put(F, ox + stepX(i), y, cell(tile, 2));
      }
    }
    // the three sounds
    for (int k = 0; k < 3; ++k) {
      const int x = ox + 1 + k * 10;
      const bool sel = tr.sound % 3 == k;
      const uint8_t pal = sel ? 3 : 4;
      block(p_, F, x, 25, 9, 4, pal, isPressed(id(K_SOUND, k)));
      char b[8];
      snprintf(b, sizeof b, "%.6s", soundName(r, uint8_t(k)));
      p_.fill(F, x + 1, 26, 7, 2, cell(' ', pal));
      textCentered(p_, F, x + 1, 7, 26, b, pal, true);
      snprintf(b, sizeof b, "%d", k + 1);
      textCentered(p_, F, x + 1, 7, 27, b, pal, true);
    }
    // the level and mute
    p_.fill(F, ox, 29, COLS, 1, 0);
    text(p_, F, ox + 1, 30, "LEVEL", 0);
    p_.fill(F, ox + 1, 31, 20, 2, 0);
    meter(p_, F, ox + 2, 31, 19, tr.level * 152 / 64, T::METER, 5);
    block(p_, F, ox + 22, 30, 7, 3, tr.mute ? 6 : 4, isPressed(id(K_MUTE, 0)));
    textCentered(p_, F, ox + 22, 6, 31, "MUTE", tr.mute ? 6 : 4, true);
    block(p_, F, ox + 1, 33, 13, 3, 4, isPressed(id(K_DEMO, 0)));
    textCentered(p_, F, ox + 1, 12, 34, "DEMO", 4, true);
    block(p_, F, ox + 15, 33, 14, 3, 4, isPressed(id(K_CLEAR, 0)));
    textCentered(p_, F, ox + 15, 13, 34, "CLEAR", 4, true);
    keys(ox, "BACK", "");
  }

  static const char* soundName(groove::Role r, uint8_t sound) {
    if (r == groove::BASS && sound % 3 == 0) return "DTMF Tones";  // the phone's own line (line.h)
    const uint8_t preset = groove::soundPreset(r, sound % 3);
    return r == groove::DRUMS ? mc::chip::RHYTHM_PRESET_NAMES[preset] : mc::chip::MELODY_PRESET_NAMES[preset];
  }

  void drawOptions(int ox) {
    const groove::Settings& s = band_.sim.settings;
    block(p_, F, ox + 1, 2, 28, 34, 0);
    block(p_, F, ox + 2, 3, 14, 3, 5);
    text(p_, F, ox + 4, 4, "OPTIONS", 5, true);
    char b[24];
    snprintf(b, sizeof b, "SIM %d", slot_ + 1);
    p_.fill(F, ox + 17, 4, 10, 1, cell(' ', 0));
    textRight(p_, F, ox + 27, 4, b, 3);
    for (int i = 0; i < ROW_COUNT; ++i) {
      const int y = 7 + i * 3;
      const bool sel = i == row_ && i != ROW_ABOUT;
      p_.fill(F, ox + 2, y - 1, 26, 3, cell(' ', 0));
      if (sel) block(p_, F, ox + 2, y - 1, 26, 3, 1);
      const uint8_t pal = sel ? 1 : 0;
      int kind = 0, pos = 0;  // 1 slider, 2 volume meter
      switch (i) {
        case ROW_TEMPO: snprintf(b, sizeof b, "%d", s.bpm), kind = 1, pos = (s.bpm - 60) * 21 / 140; break;
        case ROW_SWING: snprintf(b, sizeof b, "%d%%", s.swing), kind = 1, pos = (s.swing - 50) * 21 / 25; break;
        case ROW_KEY: snprintf(b, sizeof b, "%s", groove::KEY_NAMES[s.key]); break;
        case ROW_SCALE: snprintf(b, sizeof b, "%s", groove::SCALE_NAMES[s.scale]); break;
        case ROW_CHORDS: snprintf(b, sizeof b, "%s", groove::LOOPS[s.loopPreset].name); break;
        case ROW_VOLUME: volumeText(s.volume, b), kind = 2; break;
        case ROW_CALLS: snprintf(b, sizeof b, "%s", s.calls == 0 ? "NEVER" : (s.calls == 1 ? "RARELY" : "OFTEN")); break;
        case ROW_SIM: snprintf(b, sizeof b, "%d", slot_ + 1); break;
        default: snprintf(b, sizeof b, ">"); break;
      }
      static const char* const LABELS[ROW_COUNT] = {"TEMPO", "SWING", "ROOT", "NETWORK", "CHORDS", "VOLUME", "CALLS", "SIM", "ABOUT + TEST"};
      if (sel) {
        p_.put(F, ox + 3, y, cell(T::ARROW_L, pal));
        p_.put(F, ox + 26, y, cell(T::ARROW_R, pal));
      }
      text(p_, F, ox + (sel ? 5 : 3), y, LABELS[i], pal, sel);
      textRight(p_, F, ox + (sel ? 25 : 27), y, b, sel ? 1 : 3, sel);
      if (i == ROW_SIM && (loaded_ || saved_)) {
        const int n = loaded_ ? loaded_ : saved_;
        const char* note = loaded_ > 0 ? "LOADED" : (saved_ > 0 ? "SAVED" : "NOT SAVED");
        text(p_, F, ox + 12, y, note, pal, sel);
        if (n > 0) --(loaded_ ? loaded_ : saved_);
        else ++(loaded_ ? loaded_ : saved_);
      }
      if (sel) continue;
      if (kind == 1)
        for (int k = 0; k < 22; ++k)
          p_.put(F, ox + 4 + k, y + 1, cell(uint16_t(k == pos ? T::SLIDER + 1 : (k < pos ? T::SLIDER + 2 : T::SLIDER)), 2));
      else if (kind == 2)
        meter(p_, F, ox + 4, y + 1, 22, s.volume * 176 / 64, T::METER, 4);
    }
    keys(ox, "BACK", row_ == ROW_CALLS ? "CALL ME" : "SAVE");
  }

  static void volumeText(uint8_t v, char* b) {
    int num = v, den = 64;
    while (num % 2 == 0 && den > 1) num /= 2, den /= 2;
    if (den == 1) snprintf(b, 24, "%d", num);
    else snprintf(b, 24, "%d/%d", num, den);
  }

  void drawAbout(int ox) {
    block(p_, F, ox + 1, 2, 28, 34, 0);
    block(p_, F, ox + 2, 3, 14, 3, 5);
    text(p_, F, ox + 4, 4, "ABOUT", 5, true);
    for (int i = 0; i < 20; ++i) {
      const int y = 8 + i;
      if (y >= 30) break;
      p_.fill(F, ox + 2, y, 26, 1, cell(' ', 0));
      const char* line = host_.about(i);
      if (!line) continue;
      char b[27];
      snprintf(b, sizeof b, "%.26s", line);
      text(p_, F, ox + 2, y, b, i == 0 ? 3 : 0);
    }
    block(p_, F, ox + 7, 31, 16, 4, 6, isPressed(id(K_TEST, 0)));
    p_.fill(F, ox + 8, 32, 14, 2, cell(' ', 6));
    textCentered(p_, F, ox + 7, 15, 32, "HARDWARE", 6, true);
    textCentered(p_, F, ox + 7, 15, 33, "TEST", 6, true);
    keys(ox, "BACK", "");
  }


  // --- sleep ---
  void goToSleep() {
    for (int t = 0; t < Band::TRACKS; ++t) touched_[t] = false, band_.setOpen(t, false);
    band_.sleep();
  }

  // --- the phone: a real phone first; its bassline is what dialing leaves behind ---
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

  using Lcd = dots::Panel<24, 8>;
  using Pad = dots::Panel<12, 7>;

  // The CHR-RAM tiles the LCD and the pads draw into: the start screen's pool past its title
  // letters, the drawing surface, the first pool, the free end of bank 3.
  void bindPanels() {
    uint16_t free[Lcd::TW * Lcd::TH + 2 * Pad::TW * Pad::TH];
    int n = 0;
    auto take = [&](uint16_t from, int count) {
      for (int i = 0; i < count && n < int(sizeof free / sizeof free[0]); ++i) free[n++] = uint16_t(from + i);
    };
    take(uint16_t(T::TITLE + 32), T::POOL2_N - 32);
    take(T::SURFACE, 144);
    take(T::POOL1, T::POOL1_N);
    take(0x349, 0x370 - 0x349);
    lcd_.bind(free);
    pad_[0].bind(free + Lcd::TW * Lcd::TH);
    pad_[1].bind(free + Lcd::TW * Lcd::TH + Pad::TW * Pad::TH);
  }

  int phoneHit(int cx, int cy) const {
    if (cx >= 27 && cy >= 2 && cy <= 11) return id(K_WHEEL, 0);  // the contrast wheel
    if (cy >= 12 && cy <= 14)
      for (int i = 0; i < (phonePage_ == 0 ? 3 : 1); ++i)
        if (cx >= SOFT_X[i] && cx < SOFT_X[i] + SOFT_W[i]) return id(K_PAGE, i);
    if (phonePage_ == 0) {
      for (int k = 0; k < 12; ++k)
        if (cx >= keyX(k) && cx < keyX(k) + 8 && cy >= keyY(k) && cy < keyY(k) + 5) return id(K_KEY, k);
      return NONE_HIT;
    }
    if (cy >= PAD_Y - 1 && cy <= PAD_Y + 7)
      for (int i = 0; i < 2; ++i)
        if (cx >= padX(i) - 1 && cx <= padX(i) + 12) return id(K_PAD, i);
    if (cy >= 28 && cy < 33) return id(K_SOUND, cx / 10);
    return NONE_HIT;
  }

  // A pad touched at (x, y): its two knobs, where the finger is.
  void padAt(int i, int x, int y, uint32_t ms) {
    auto clamp = [](int v) { return uint8_t(v < 0 ? 0 : (v > 255 ? 255 : v)); };
    const int x0 = padX(i) * TILE, y1 = (PAD_Y + 7) * TILE - 1;
    const uint8_t kx = clamp((x - x0) * 255 / (12 * TILE - 1)), ky = clamp((y1 - y) * 255 / (7 * TILE - 1));
    uint8_t* knob = band_.sim.tracks[groove::BASS].knob;
    if (i == 0) knob[0] = kx, knob[1] = ky;  // TONE: cutoff, resonance
    else knob[3] = kx, knob[2] = ky;         // RING: decay, envelope
    edited(ms);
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

  void keyDown(int k, uint32_t ms) {
    const char key = KEYS[k];
    keyAppended_ = false;
    band_.dtmf(key);  // the key's own two tones, as a real keypad sends them
    if (storing_) {  // STORE, then the key to keep the number on
      storing_ = false;
      char b[32];
      uint8_t pat[16];
      const int d = key - '1';
      if (d < 0 || d >= groove::SIM_CONTACTS) return show("NOT STORED", ms);
      if (!dialPattern(pat)) memcpy(pat, band_.sim.tracks[groove::BASS].pattern, 16);
      groove::Contact& c = band_.sim.book[d];
      c.used = 1;
      memcpy(c.pattern, pat, 16);
      snprintf(b, sizeof b, "STORED: %s", CONTACT_NAMES[d]);
      show(b, ms);
      edited(ms);
      return;
    }
    if (!dialing_) dial_[0] = 0, dialing_ = true;  // a new number
    int n = int(strlen(dial_));
    const bool digit = key >= '0' && key <= '9';
    if (digit && dialSteps() >= 16) return;
    if (!digit && (n == 0 || n >= DIAL_MAX)) return;  // a modifier needs a step before it
    if (n >= DIAL_MAX) return;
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
  }

  // A key held: speed dial, the contact on that key called.
  void speedDial(int k, uint32_t ms) {
    const int d = KEYS[k] - '1';
    if (d < 0 || d >= groove::SIM_CONTACTS) return;
    char b[32];
    const groove::Contact& c = band_.sim.book[d];
    if (!c.used) {
      if (keyAppended_ && dial_[0]) dial_[strlen(dial_) - 1] = 0;  // the key's digit taken back
      snprintf(b, sizeof b, "NO NUMBER ON %d", d + 1);
      return show(b, ms);
    }
    memcpy(band_.sim.tracks[groove::BASS].pattern, c.pattern, 16);
    dialFrom(c.pattern);
    contact_ = d;
    calledAt_ = ms;
    snprintf(b, sizeof b, "CALLING %s", CONTACT_NAMES[d]);
    show(b, ms);
    band_.touchSound(Band::FIX, 40);
    edited(ms);
  }

  // CLEAR: dialing, the last key taken back; on a call, the call ended (the line goes quiet).
  void clearKey(uint32_t ms) {
    storing_ = false;
    const int n = int(strlen(dial_));
    if (dialing_ && n) {
      dial_[n - 1] = 0;
      return;
    }
    memset(band_.sim.tracks[groove::BASS].pattern, 0, 16);
    dial_[0] = 0, dialing_ = true, contact_ = -1;
    show("CALL ENDED", ms);
    edited(ms);
  }

  // CALL: the number dialed becomes the pattern, looped to fill 16 steps.
  void call(uint32_t ms) {
    uint8_t pat[16];
    if (!dialPattern(pat)) return;
    memcpy(band_.sim.tracks[groove::BASS].pattern, pat, 16);
    dialing_ = false;
    contact_ = -1;
    for (int i = 0; i < groove::SIM_CONTACTS; ++i)
      if (band_.sim.book[i].used && memcmp(band_.sim.book[i].pattern, pat, 16) == 0) contact_ = i;
    calledAt_ = ms;
    char b[32];
    snprintf(b, sizeof b, "CALLING %s", contact_ >= 0 ? CONTACT_NAMES[contact_] : "...");
    show(b, ms);
    edited(ms);
  }

  // The LCD's palette at a contrast: gap, off, ghost, on. The wheel turns the sound too (Band::setContrast).
  void lcdContrast() {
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
    const groove::Track& tr = band_.sim.tracks[groove::BASS];
    Lcd& l = lcd_;
    l.clear();
    char b[40];
    const bool msg = lcdMsg_[0] && now_ - lcdMsgAt_ < SHOW_MS;
    if (phonePage_ == 0) {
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
      snprintf(b, sizeof b, "LINE %d %.17s", tr.sound % 3 + 1, soundName(groove::BASS, tr.sound));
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
      const bool held = down_ && pressed_ == id(K_PAD, i) && (frames_ / 4) % 2;
      for (int k = -2; k <= 2; ++k) d.dot(hx + k, hy - 2, held ? 0 : 3), d.dot(hx + k, hy + 2, held ? 0 : 3), d.dot(hx - 2, hy + k, held ? 0 : 3),
          d.dot(hx + 2, hy + k, held ? 0 : 3);
      d.place(p_, F, ox + padX(i), PAD_Y, uint8_t(1 + i));
      d.commit(p_, chr_, padX(i) * TILE, PAD_Y * TILE, false);
    }
  }

  void drawPhone(int ox) {
    const groove::Track& tr = band_.sim.tracks[groove::BASS];
    if (!dialInit_) dialFrom(tr.pattern), dialInit_ = true, calledAt_ = now_;
    char b[32];
    // the LCD in its bezel, the contrast wheel beside it
    p_.fill(F, ox, 2, COLS, 35, 0);
    mc::ppu::frame(p_, F, ox + 1, 2, 26, 10, T::INSET, 4);
    drawLcd(ox);
    const bool turning = down_ && pressed_ == id(K_WHEEL, 0);
    for (int y = 2; y <= 11; ++y) {
      const bool lit = y == 11 - contrast_ * 2;
      const uint16_t t = ((y + contrast_) % 2) ? T::RULE : T::SOLID1;
      p_.put(F, ox + 27, y, cell(lit ? T::SOLID3 : t, turning ? 6 : 4));
      p_.put(F, ox + 28, y, cell(lit ? T::SOLID3 : t, turning ? 6 : 4));
    }
    // the soft keys under the LCD: the other page; on NUMBER, STORE and CLEAR
    static const char* const SOFT[2][3] = {{"DIALTONE", "STORE", "CLEAR"}, {"NUMBER", "", ""}};
    for (int i = 0; i < 3; ++i) {
      const char* label = SOFT[phonePage_][i];
      if (!*label) continue;
      const bool sel = i == 1 && storing_;
      const uint8_t pal = sel ? 6 : 4;
      block(p_, F, ox + SOFT_X[i], 12, SOFT_W[i], 3, pal, isPressed(id(K_PAGE, i)));
      p_.fill(F, ox + SOFT_X[i] + 1, 13, SOFT_W[i] - 2, 1, cell(' ', pal));
      textCentered(p_, F, ox + SOFT_X[i] + 1, SOFT_W[i] - 2, 13, label, pal, true);
    }
    if (phonePage_ == 0) {
      static const char* const letters[12] = {"", "ABC", "DEF", "GHI", "JKL", "MNO", "PQRS", "TUV", "WXYZ", "", "+", ""};
      for (int k = 0; k < 12; ++k) {
        const int x = ox + keyX(k), y = keyY(k);
        const bool down = down_ && pressed_ == id(K_KEY, k) && cracking_ < 0;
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
        block(p_, F, x, 28, 9, 5, pal, isPressed(id(K_SOUND, k)));
        p_.fill(F, x + 1, 29, 7, 3, cell(' ', pal));
        snprintf(b, sizeof b, "LINE %d", k + 1);
        textCentered(p_, F, x + 1, 7, 29, b, pal, true);
        snprintf(b, sizeof b, "%.6s", soundName(groove::BASS, uint8_t(k)));
        textCentered(p_, F, x + 1, 7, 31, b, pal, true);
      }
    }
    keys(ox, "BACK", phonePage_ == 0 ? (dialing_ ? "CALL" : "REDIAL") : "");
  }

  // The button bar: left and right as given, the middle HOME (none on home), or FIX SCREEN while
  // the glass is broken.
  void keys(int ox, const char* left, const char* right) {
    p_.fill(F, ox, TIP_ROW, COLS, 1, cell(' ', 0));
    textCentered(p_, F, ox, COLS, TIP_ROW, tip(), 0);
    const char* middle = cracks() ? "FIX" : (screen_ == HOME && !wipe_ ? "" : "HOME");
    const int pressed = down_ && kindOf(pressed_) == K_SOFT && cracking_ < 0 ? indexOf(pressed_) : -1;
    buttonBar(p_, ox, left, middle, right, pressed);
  }

public:
  // --- the light sensor ---
  // A reading of the light sensor, raw (0..4095), once a frame. Brightness is the master filter's
  // cutoff (the room's light, within the range seen lately: dark closes it, bright opens it) and
  // the colours' drift (darker, the wheel's hues drift round, up to three hues); a flash (a
  // torch) rolls the step playing for a beat. On the CYD a darker room reads higher (confirmed by
  // Sebastian's unit, 2026-12-18).
  static constexpr bool LIGHT_DARK_IS_HIGH = true;
  static constexpr int LIGHT_SPAN_MIN = 300, DRIFT_MAX = 24;  // eighths of a hue
  void light(int raw, uint32_t ms) {
    const int b = LIGHT_DARK_IS_HIGH ? 4095 - raw : raw;  // brightness
    if (lightLo_ < 0) lightLo_ = lightHi_ = lightLast_ = b;
    // the range seen lately: widened at once, narrowed over half a minute
    if (b < lightLo_) lightLo_ = b;
    else lightLo_ += (b - lightLo_) / 900;
    if (b > lightHi_) lightHi_ = b;
    else lightHi_ -= (lightHi_ - b) / 900;
    const int span = lightHi_ - lightLo_ > LIGHT_SPAN_MIN ? lightHi_ - lightLo_ : LIGHT_SPAN_MIN;
    int want = (b - lightLo_) * 255 / span;
    want = want < 0 ? 0 : (want > 255 ? 255 : want);
    lightPos_ += (want - lightPos_) / 3 + (want > lightPos_ ? 1 : (want < lightPos_ ? -1 : 0));
    band_.setLight(uint8_t(lightPos_));
    // the colours drift an eighth of a hue every third frame toward where the light says
    const int drift = (255 - lightPos_) * DRIFT_MAX / 255, now = p_.hueDrift();
    if (frames_ % 3 == 0 && drift != now) p_.setHueDrift(int16_t(now + (drift > now ? 1 : -1)));
    const int jump = (lightHi_ - lightLo_) / 3 > 300 ? (lightHi_ - lightLo_) / 3 : 300;
    if (b - lightLast_ > jump && ms - lastFlash_ > 400) band_.flash(), lastFlash_ = ms;
    lightLast_ = b;
  }
  int lightLevel() const { return lightPos_; }
  // The antenna (main.cpp, every pass): how near a hand is, 0..1. It bends the pitch (Band::setBend)
  // and, while a hand is near, the signal bars show it: reception.
  void antenna(float closeness) {
    const float c = closeness < 0 ? 0 : (closeness > 1 ? 1 : closeness);
    antenna_ = uint8_t(c * 255.0f + 0.5f);
    band_.setBend(antenna_);
  }
  int antennaLevel() const { return antenna_; }

private:

  // --- the incoming call ---
  static constexpr int CALL_BTN_ROW = 21;
  // Now and then (Options: CALLS), while the band plays, the phone rings; ringing, the call screen
  // comes over whatever is open, and goes back there when the call is over.
  void calls(uint32_t ms) {
    const groove::Settings& s = band_.sim.settings;
    bool playing = false;
    for (int t = 0; t < Band::TRACKS; ++t) playing |= band_.isOpen(t);
    if (screen_ == START || !s.calls || !playing || band_.sleeping() || band_.callPending()) {
      nextRing_ = 0;
    } else if (!nextRing_) {  // rarely: every 3 to 5 minutes; often: every 1 to 2
      const uint32_t base = s.calls == 1 ? 180000 : 60000;
      nextRing_ = ms + base + look::hash(int(ms / 1000), 11) % base;
    } else if (int32_t(ms - nextRing_) >= 0) {
      ringNow(ms);
    }
    if (band_.call() == Band::RINGING && !callShown_ && !wipe_) {
      callShown_ = true, picked_ = -1;
      callFrom_ = screen_ == CALL ? HOME : screen_;
      if (screen_ == OPTIONS || screen_ == ABOUT) callFrom_ = optionsFrom_;
      go(CALL);
    }
    if (callShown_ && !band_.callPending()) {
      callShown_ = false;
      if (screen_ == CALL && !wipe_) go(callFrom_);
    }
  }
  void ringNow(uint32_t ms) {
    if (band_.callPending()) return;
    caller_ = int(look::hash(int(ms / 7), 13) % groove::SIM_CONTACTS), picked_ = -1, nextRing_ = 0;
    band_.ring();
  }

  void drawCall(int ox) {
    static const char* const BUTTONS[4] = {"ANSWER", "DROP", "SPEAKER", "MAILBOX"};
    static const char* const WHAT[4] = {"A FILL", "A BREAK", "A BUILD-UP", "A STUTTER"};
    static const char* const DOING[4] = {"TALKING...", "CALL DROPPED", "ON SPEAKER", "BEEP! LEAVE A MESSAGE"};
    const Band::Call c = band_.call();
    const bool ringing = c == Band::RINGING || c == Band::NO_CALL;
    block(p_, F, ox + 2, 3, 26, 4, 5);
    p_.fill(F, ox + 3, 4, 24, 2, cell(' ', 5));
    textCentered(p_, F, ox + 3, 24, 4, ringing ? "INCOMING CALL" : "ON THE LINE", 5, true);
    textCentered(p_, F, ox + 3, 24, 5, CONTACT_NAMES[caller_], 5, true);
    // the handset, shaking while it rings
    const int shake = ringing && (frames_ / 3) % 2 ? 1 : 0;
    p_.fill(F, ox + 12, 9, 6, 4, 0);
    mc::ppu::block(p_, F, ox + 13 + shake - (ringing && (frames_ / 3) % 4 == 3 ? 1 : 0), 9, 3, 3, T::icon(0), 6);
    p_.fill(F, ox + 1, 14, 28, 1, cell(' ', 0));
    textCentered(p_, F, ox + 1, 28, 14, c == Band::RINGING ? "RING RING..." : (c >= Band::ANSWER ? DOING[c - Band::ANSWER] : ""), 0);
    p_.fill(F, ox + 1, 16, 28, 1, cell(' ', 0));
    if (c >= Band::ANSWER) meter(p_, F, ox + 4, 16, 22, band_.callProgress() * 176 / 255, T::METER, 0);
    else if (c == Band::RINGING) meter(p_, F, ox + 4, 16, 22, 176 - band_.callProgress() * 176 / 255, T::METER, 0);
    for (int i = 0; i < 4; ++i) {
      const int x = ox + 2 + (i % 2) * 13, y = CALL_BTN_ROW + (i / 2) * 5;
      const bool on = picked_ == i || (isPressed(id(K_CALL, i)) && c == Band::RINGING);
      if (picked_ >= 0 && picked_ != i) {
        p_.fill(F, x, y, 13, 4, 0);
        mc::ppu::frame(p_, F, x, y, 13, 4, T::CARD, 0);
        p_.fill(F, x + 1, y + 1, 11, 2, cell(' ', 0));
        textCentered(p_, F, x + 1, 11, y + 1, BUTTONS[i], 0);
        continue;
      }
      block(p_, F, x, y, 13, 4, uint8_t(1 + i), on);
      p_.fill(F, x + 1, y + 1, 11, 2, cell(' ', uint8_t(1 + i)));
      textCentered(p_, F, x + 1, 11, y + 1, BUTTONS[i], uint8_t(1 + i), true);
      textCentered(p_, F, x + 1, 11, y + 2, WHAT[i], uint8_t(1 + i), true);
    }
    keys(ox, c == Band::RINGING ? "IGNORE" : "BACK", "");
  }

  // --- the start screen ---
  static constexpr const char* TITLE_TEXT = "CELL-PHONE";
  static constexpr const char* TITLE_GLYPHS = "CELPHON-";
  void inkTitle() {  // the title's letters twice the size, into free CHR (they are drawn by code)
    for (int g = 0; TITLE_GLYPHS[g]; ++g) {
      const uint16_t t = uint16_t(T::TITLE + g * 4);
      tiles::inkBig(chr_.tile(t), chr_.tile(uint16_t(t + 1)), chr_.tile(uint16_t(t + 2)), chr_.tile(uint16_t(t + 3)), TITLE_GLYPHS[g]);
      for (int k = 0; k < 4; ++k) p_.touchTile(uint16_t(t + k));
    }
  }
  void drawStart(int ox) {
    // the title's colours chase along its letters: palettes 1..5 turned through the neon hues
    static const uint8_t HUES[6] = {MAGENTA, ORANGE, AMBER, LIME, CYAN, VIOLET};
    for (int k = 0; k < 5; ++k) {
      const uint8_t h = HUES[(k + frames_ / 4) % 6];
      p_.setBgPalette(uint8_t(1 + k), BLACK, m(0, h), m(1, h), m(2, h));
    }
    p_.fill(F, ox, 0, COLS, ROWS, 0);
    const int n = int(strlen(TITLE_TEXT)), x0 = ox + (COLS - 2 * n) / 2;
    for (int i = 0; i < n; ++i) {
      const int g = int(strchr(TITLE_GLYPHS, TITLE_TEXT[i]) - TITLE_GLYPHS);
      const uint16_t t = uint16_t(T::TITLE + g * 4);
      const uint8_t pal = uint8_t(1 + i % 5);
      p_.put(F, x0 + 2 * i, 9, cell(t, pal)), p_.put(F, x0 + 2 * i + 1, 9, cell(uint16_t(t + 1), pal));
      p_.put(F, x0 + 2 * i, 10, cell(uint16_t(t + 2), pal)), p_.put(F, x0 + 2 * i + 1, 10, cell(uint16_t(t + 3), pal));
    }
    textCentered(p_, F, ox, COLS, 13, "THE GROOVE PHONE", 0);
    mc::ppu::block(p_, F, ox + 13, 17, 3, 3, T::icon(0), 6);
    p_.setColour(7, 3, (frames_ / 15) % 2 ? BLACK : WHITE);  // the blink: one colour, no redraw
    textCentered(p_, F, ox, COLS, 27, "PUSH SCREEN TO CONTINUE", 7);
    textCentered(p_, F, ox, COLS, 37, "MICROCELL 2026", 0);
  }

  // --- the broken screen ---
  // A crack is open (level 255) while held, and closes partly when the finger lifts, to its
  // floor, which every reopening raises; its level is how much of its effect the mix gets. Its
  // kind (stutter, crush, low-pass) is where in the area it broke: left, middle or right third.
  struct Crack {
    bool on = false;
    uint8_t kind = 0, level = 0, floor = 0;
    int16_t x = 0, y = 0;            // the impact
    int16_t dx[DROPS], dy[DROPS];  // liquid crystal squeezed out, in screen pixels
    uint8_t drops = 0, born = 0;
    int16_t lastX = 0, lastY = 0;
    uint8_t baseX = 128, baseY = 128;  // the effect's XY when the finger went down on it
  };
  static constexpr uint8_t FIRST_FLOOR = 72, FLOOR_STEP = 40, FLOOR_MAX = 200;

  // The screen's view-only part, where the glass breaks (pixels); none on the start screen.
  bool crackArea(int& x, int& y, int& w, int& h) const {
    switch (screen_) {
      case START: return false;
      case HOME: x = 8, y = 16, w = 224, h = 24; return true;                      // the SIM's block
      case groove::BASS: x = LCD_X * TILE, y = LCD_Y * TILE, w = 192, h = 64; return true;  // the LCD
      case OPTIONS: x = 16, y = 24, w = 112, h = 24; return true;                 // the title block
      case CALL: x = 16, y = 24, w = 208, h = 32; return true;                    // the title block
      case groove::DRUMS: x = 64, y = 20, w = 72, h = 16; return true;           // the shelf of flasks
      case groove::CHORDS: x = Arcade::FX, y = Arcade::FY, w = 224, h = 192; return true;  // the dig
      case groove::OFFICE: x = 8, y = 24, w = 224, h = 48; return true;                    // the wall over the desk
      case groove::ARPS: x = 8, y = Jets::HEAD_ROW * TILE, w = 224, h = 16; return true;  // the scoreboard
      case groove::MELODY: x = 8, y = Dance::HEAD_ROW * TILE, w = 224, h = 24; return true;  // the scoreboard
      case groove::NOISE: x = 16, y = (Modem::TERM_ROW + 1) * TILE, w = 208, h = Modem::LINES * TILE; return true;  // the terminal
      case ABOUT: x = 16, y = 64, w = 208, h = 176; return true;                  // the lines
      default: x = 40, y = 24, w = 184, h = 24; return true;                      // the app's header
    }
  }
  bool inCrackArea(int px, int py) const {
    int x, y, w, h;
    return !wipe_ && crackArea(x, y, w, h) && px >= x && px < x + w && py >= y && py < y + h;
  }
  // The crack a hold at (x, y) is on: one within reach, or, with every crack used, the nearest.
  int nearestCrack(int x, int y) const {
    int best = -1, bestD = 0;
    for (int c = 0; c < CRACKS; ++c) {
      if (!crack_[c].on) continue;
      const int d = (crack_[c].x - x) * (crack_[c].x - x) + (crack_[c].y - y) * (crack_[c].y - y);
      if (best < 0 || d < bestD) best = c, bestD = d;
    }
    if (best >= 0 && bestD > REACH_PX * REACH_PX && cracks() < CRACKS) return -1;
    return best;
  }

  void breakScreen(int x, int y) {
    int c = 0;
    while (c < CRACKS && crack_[c].on) ++c;
    if (c == CRACKS) return;
    int ax = 0, ay = 0, aw = SCREEN_W, ah = 0;
    crackArea(ax, ay, aw, ah);
    uint8_t kind = uint8_t((x - ax) * 3 / aw);
    for (int k = 0; k < CRACKS; ++k)  // a kind already broken: the next one
      if (k != c && crack_[k].on && crack_[k].kind == kind) kind = uint8_t((kind + 1) % Glitch::KINDS);
    Crack& k = crack_[c];
    k = Crack();
    k.on = true, k.kind = kind, k.x = int16_t(x), k.y = int16_t(y), k.lastX = k.x, k.lastY = k.y, k.born = uint8_t(frames_);
    k.dx[0] = k.x, k.dy[0] = k.y, k.drops = 1, k.level = 160, k.floor = FIRST_FLOOR;
    Glitch::Slot& g = band_.glitch.slot[kind];
    g.x = 128, g.y = 128, g.amount = k.level, g.on = 1;
    hold(c);
    band_.touchSound(Band::CRACK, uint8_t(y * 255 / SCREEN_H));
    whiteout_ = 3;  // the glass flashes as it breaks
  }

  // A crack held again: it opens wider, and stays wider when let go.
  void reopen(int c) {
    Crack& k = crack_[c];
    k.floor = uint8_t(k.floor + FLOOR_STEP > FLOOR_MAX ? FLOOR_MAX : k.floor + FLOOR_STEP);
    hold(c);
    band_.touchSound(Band::CRACK, uint8_t(k.y * 255 / SCREEN_H));
  }
  void hold(int c) {
    Crack& k = crack_[c];
    const Glitch::Slot& g = band_.glitch.slot[k.kind];
    k.baseX = g.x, k.baseY = g.y;
    cracking_ = c;
    longDone_ = true;
  }

  // The finger dragged on a crack shifts its effect from where it was, and squeezes crystal out.
  void squeeze(int c, int x, int y) {
    Crack& k = crack_[c];
    auto clamp = [](int v) { return uint8_t(v < 0 ? 0 : (v > 255 ? 255 : v)); };
    band_.glitch.slot[k.kind].x = clamp(k.baseX + (x - startX_) * 2);
    band_.glitch.slot[k.kind].y = clamp(k.baseY + (startY_ - y) * 2);  // up is more
    const int ddx = x - k.lastX, ddy = y - k.lastY;
    if (ddx * ddx + ddy * ddy >= 12 * 12 && k.drops < DROPS) {
      k.dx[k.drops] = int16_t(x), k.dy[k.drops] = int16_t(y), ++k.drops;
      k.lastX = int16_t(x), k.lastY = int16_t(y);
    }
  }

  void fix() {
    for (int c = 0; c < CRACKS; ++c) crack_[c].on = false;
    band_.glitch.clear();
    band_.touchSound(Band::FIX, 128);
    cracking_ = -1;
    p_.hideSprites(CRACK_SPRITE, uint8_t(CRACK_SPRITE + CRACKS * 16));
  }

  void drawCracks() {
    if (cracks()) p_.cycle(6, true);  // the crystal shimmers
    for (int c = 0; c < CRACKS; ++c) {
      Crack& k = crack_[c];
      const uint8_t base = uint8_t(CRACK_SPRITE + c * 16);
      if (!k.on) continue;
      // open while held, closing to its floor when let go
      if (cracking_ == c) k.level = uint8_t(k.level + 24 > 255 ? 255 : k.level + 24);
      else if (k.level > k.floor) k.level = uint8_t(k.level - 8 < k.floor ? k.floor : k.level - 8);
      band_.glitch.slot[k.kind].amount = k.level;
      auto put = [&](uint8_t i, int x, int y, uint16_t tile, uint8_t pal, uint8_t flags) {
        Sprite& s = p_.sprite(uint8_t(base + i));
        s.x = int16_t(x), s.y = int16_t(y), s.tile = tile, s.pal = pal, s.flags = flags;
      };
      // the drops first, so the glass lies over them; fewer show as it closes
      const int age = uint8_t(frames_ - k.born), shown = 1 + (k.drops - 1) * k.level / 255;
      for (int d = 0; d < DROPS; ++d) {
        if (d >= shown) {
          put(uint8_t(5 + d), 0, 0, 0, 6, S_HIDDEN);
          continue;
        }
        const bool big = d == 0 ? age > 8 : (d % 2 == 0);
        put(uint8_t(5 + d), k.dx[d] - (big ? 8 : 4), k.dy[d] - (big ? 8 : 4) + (d == 0 ? 0 : (age / 8) % 2), big ? T::SPR_BLOB : T::SPR_DROP,
            6, uint8_t(big ? S_BIG : 0));
      }
      const uint8_t arms = k.level > 140 ? 0 : S_HIDDEN;  // a crack closed down to its impact
      put(0, k.x - 8, k.y - 8, T::SPR_CRACK, 7, S_BIG);
      put(1, k.x + 4, k.y + 4, T::SPR_CRACK_ARM, 7, S_BIG | arms);
      put(2, k.x - 20, k.y + 4, T::SPR_CRACK_ARM, 7, S_BIG | S_HFLIP | arms);
      put(3, k.x + 4, k.y - 20, T::SPR_CRACK_ARM, 7, S_BIG | S_VFLIP | arms);
      put(4, k.x - 20, k.y - 20, T::SPR_CRACK_ARM, 7, S_BIG | S_HFLIP | S_VFLIP | arms);
    }
  }

  // The one line of tips over the button bar: what this screen does, a few in turn.
  const char* tip() const {
    const int turn = int(frames_ / 120);  // four seconds each
    auto pick = [&](std::initializer_list<const char*> l) { return l.begin()[turn % int(l.size())]; };
    if (cracking_ >= 0) return "DRAG TO SHIFT, LIFT TO CLOSE";
    if (screen_ == groove::BASS) {
      if (storing_) return "NOW THE KEY TO STORE IT ON";
      if (phonePage_ == 0)
        return dialing_ ? pick({"DIAL, THEN CALL", "* ACCENTS, # SLIDES, 0 RESTS"})
                        : pick({"DIAL A NUMBER, THEN CALL", "HOLD A KEY: SPEED DIAL", "STORE, THEN A KEY: A CONTACT",
                                "HOLD THE LCD TO CRACK IT", "THE WHEEL: LCD CONTRAST"});
      return pick({"DRAG TONE AND RING", "LINE: ANOTHER DIAL TONE", "HOLD THE LCD TO CRACK IT"});
    }
    if (cracks()) return pick({"HOLD A CRACK TO OPEN IT", "FIX MENDS THE GLASS"});
    switch (screen_) {
      case groove::DRUMS:
        return pick({"PICK A VERB, THEN A PART", "TAP A CARTRIDGE TO LOAD IT", "DRAG A COIL: PITCH, DECAY", "USE THE FLYWHEEL: ON, OFF", "KICK A PART: IT CHANGES", "HOLD A PART: IT BREAKS",
                     "HOLD THE SHELF TO CRACK IT"});
      case groove::CHORDS:
        return pick({"STEER THE DIGGER WITH THE PAD", "FLAG: THIS SPOT IS THE BAR NOW", "DEEPER EARTH, RICHER CHORDS", "PUMP A BUG FOUR TIMES",
                     "A GEM PICKS THE STYLE", "DEEP DOWN THE LAMP DIMS", "COME UP FOR AIR: LONG CHORDS", "BUGS NEAR: THE CHORDS BITE", "HOLD THE DIG TO CRACK IT"});
      case groove::OFFICE:
        return pick({"TAP A DAY: BOOK THE MACHINE", "- AND +: A MACHINE'S PACE", "PAPER AND INK: THE SOUND", "CORNER, OPEN PLAN, CELLAR", "PRIORITIZE: ALL RESHUFFLED",
                     "HOLD THE WALL TO CRACK IT"});
      case groove::ARPS:
        return pick({"DRAG THE PLANE: IT FIRES", "SHOOT AN ALIEN: A NOTE", "SHOOT A STAR: NOTE OFF", "FLY HIGH: HIGHER NOTES",
                     "SIDEWAYS: PLAIN, BOUNCE, ECHO", "HANGAR: ANOTHER PLANE", "HOLD THE SCORE TO CRACK IT"});
      case groove::MELODY:
        return pick({"TAP A LANE AS ITS ARROW HITS", "A COMBO MAKES THE MELODY LUSH", "CAUGHT STEPS STAY IN THE LOOP", "LIGHTS AND SMOKE: THE SOUND",
                     "HOLD THE SCORE TO CRACK IT"});
      case groove::NOISE:
        return pick({"ATDT DIALS THE BBS, ATA ANSWERS", "TAP A BIT: 0, 1, HELD", "+++ ESCAPES; AGAIN: ONLINE", "BAUD AND ENCODING: THE NOISE",
                     "ATH HANGS UP, ATZ RETRAINS", "HOLD THE TERMINAL TO CRACK IT"});
      case HOME: return pick({"TAP AN APP TO OPEN IT", "DRAG AN APP UP: LOUDER", "HOLD THE TOP TO CRACK IT"});
      case OPTIONS: return pick({"TAP A ROW, THEN - OR +", "SAVE KEEPS IT ON THE SIM"});
      case ABOUT: return "HOLD THE TEXT TO CRACK IT";
      case CALL:
        return band_.call() == Band::RINGING ? pick({"PICK UP: THE GROOVE ANSWERS", "IGNORE IT: IT RINGS OUT"}) : "BACK ON THE ONE";
      default: return pick({"TAP THE STEPS", "HOLD THE TOP TO CRACK IT"});
    }
  }

  StatusLine status() {
    static const char* const SHORT[groove::SCALE_COUNT] = {"MAJ", "MIN", "DOR", "MIX", "PHR", "HMN"};
    const groove::Settings& s = band_.sim.settings;
    snprintf(key_, sizeof key_, "%s %s", groove::KEY_NAMES[s.key], SHORT[s.scale % groove::SCALE_COUNT]);
    const uint32_t step = band_.step();
    // the signal bars: the mix's loudness, falling back slowly
    const int pk = band_.mixPeak();
    const int lv = pk > 20000 ? 4 : pk > 8000 ? 3 : pk > 2000 ? 2 : pk > 200 ? 1 : 0;
    level_ = lv > level_ ? lv : (frames_ % 4 == 0 && level_ > lv ? level_ - 1 : level_);
    if (antenna_ > 0) level_ = 1 + antenna_ * 3 / 255;  // a hand at the antenna: its reception
    return StatusLine{key_, s.bpm, int((step / 16) % 4) + 1, int((step / 4) % 4) + 1, level_, host_.load()};
  }

  // --- changing screens ---
  void go(int screen) {
    if (wipe_) return;
    next_ = screen;
    wipe_ = 1;
    p_.hideSprites(1, CRACK_SPRITE);  // the cracks stay: the glass is broken, not the app
    lab_.leave();
    arcade_.leave();
    office_.leave();
    dance_.leave();
    jets_.leave();
    // out: the bare backdrop with the bars as they are
    backdrop(p_, 32);
    p_.fill(F, 32, 2, COLS, 36, 0);
    for (int y = BAR_ROW; y < ROWS; ++y)
      for (int x = 0; x < COLS; ++x) p_.put(F, 32 + x, y, p_.at(F, x, y));
  }

  void stepWipe() {
    if (wipe_ <= WIPE_FRAMES) {
      wipeStep(wipe_);
      if (++wipe_ > WIPE_FRAMES) {  // out: nothing on screen uses the apps' palettes now
        screen_ = next_;
        if (screen_ == OPTIONS) row_ = ROW_TEMPO;
        if (screen_ == groove::DRUMS) lab_.enter();
        if (screen_ == groove::CHORDS) arcade_.enter();
        if (screen_ == groove::OFFICE) office_.enter();
        if (screen_ == groove::NOISE) modem_.enter();
        if (screen_ == groove::MELODY) dance_.enter(now_);
        if (screen_ == groove::ARPS) jets_.enter();
        palettesFor(screen_);
        drawScreen(screen_, 32);
      }
      return;
    }
    drawScreen(screen_, 32);
    wipeStep(wipe_ - WIPE_FRAMES);
    if (++wipe_ > 2 * WIPE_FRAMES) wipe_ = 0;
  }
  void wipeStep(int s) {
    wipe(p_, F, 32, 2, 0, 2, COLS, 38, Wipe::Diagonal, s, WIPE_FRAMES);
    wipe(p_, B, 32, 2, 0, 2, COLS, 38, Wipe::Diagonal, s, WIPE_FRAMES);
  }

  Ppu& p_;
  tiles::Chr& chr_;
  Band& band_;
  Host& host_;
  uint32_t lastDoze_ = 0;
  int screen_ = HOME, next_ = HOME, slot_ = 0, row_ = ROW_TEMPO, optionsFrom_ = HOME;
  int callFrom_ = HOME, caller_ = 3, picked_ = -1;
  uint32_t nextRing_ = 0, lastFlash_ = 0;
  int lightLo_ = -1, lightHi_ = 0, lightLast_ = 0, lightPos_ = 255;
  uint8_t antenna_ = 0;
  bool callShown_ = false;
  int wipe_ = 0;
  uint32_t frames_ = 0;
  // the finger
  bool down_ = false, dragged_ = false, longDone_ = false;
  int tx_ = 0, ty_ = 0, startY_ = 0, startLevel_ = 0, pressed_ = NONE_HIT;
  uint32_t downMs_ = 0, lastRepeat_ = 0;
  int ringX_ = -32, ringY_ = -32, ringAge_ = 99;
  int startX_ = 0, cracking_ = -1;
  Crack crack_[CRACKS];
  uint8_t oldest_ = 0, whiteout_ = 0;
  // the phone
  char dial_[DIAL_MAX + 1] = {};
  bool dialing_ = false, dialInit_ = false, storing_ = false, keyAppended_ = false;
  int phonePage_ = 0, contrast_ = 2, startContrast_ = 2, contact_ = -1;
  uint32_t calledAt_ = 0, lcdMsgAt_ = 0, subtitleAt_ = 0;
  char lcdMsg_[32] = {}, subtitle_[24] = {};
  Lcd lcd_;
  Pad pad_[2];
  Lab lab_{p_, chr_, band_};
  Arcade arcade_{p_, chr_, band_};
  Office office_{p_, chr_, band_};
  Modem modem_{p_, band_};
  Dance dance_{p_, chr_, band_};
  Jets jets_{p_, chr_, band_};
  bool shaken_ = false;
  // the apps' minute
  uint32_t now_ = 0, touchedAt_[Band::TRACKS] = {};
  bool touched_[Band::TRACKS] = {};
  // the groove kept
  bool keepPending_ = false;
  uint32_t editedMs_ = 0;
  int loaded_ = 0, saved_ = 0;
  uint8_t seenHits_[Band::TRACKS] = {}, flash_[Band::TRACKS] = {};
  char key_[12] = {};
  int level_ = 0;
};

}  // namespace cellphone
