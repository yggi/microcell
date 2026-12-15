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
// quiet; touching it (its card or its screen) opens it again. Holding anywhere still breaks the
// screen: a crack, which is an effect on the mix (glitch.h) for as long as it stays, with the
// finger dragged around it as its XY pad while liquid crystal oozes out; FIX SCREEN mends it.
//
// Until the apps' own screens exist (steps 3 to 6 of docs/cell-phone.md), each app's screen is
// its track's editor: the 16 steps on lanes, the three sounds, the level, mute, demo and clear.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../band.h"
#include "look.h"

namespace cellphone {

using namespace look;

// What the shell asks of the handset.
class Host {
public:
  virtual ~Host() = default;
  virtual bool loadSim(int slot, groove::Sim& out) = 0;     // false: the slot is empty
  virtual bool saveSim(int slot, const groove::Sim& s) = 0;
  virtual void keep(const groove::Sim& s, int slot) = 0;    // the groove as it is now, for the next start
  virtual void runTest() = 0;                               // the hardware test (restarts into it)
  virtual int load() = 0;                                   // the audio task's share of its core, 0..100
  virtual int loadPeak() { return load(); }
  virtual const char* about(int line) { (void)line; return nullptr; }  // About's lines, until nullptr
};

class Shell {
public:
  static constexpr int START = -2, HOME = -1, OPTIONS = OPTIONS_APP, ABOUT = 7;
  static constexpr uint32_t LONG_MS = 500, REPEAT_MS = 90, KEEP_MS = 3000;
  static constexpr uint32_t CRACK_MS = 600;   // a hold this long, the finger still, breaks the screen
  static constexpr int STILL_PX = 8;
  static constexpr uint32_t OPEN_MS = 60000;  // an app untouched this long fades out and closes
  static constexpr int CRACKS = Glitch::SLOTS, DROPS = 11;
  static constexpr uint8_t CRACK_SPRITE = 8;  // each crack: 16 sprites from here (impact, arms, drops)
  static constexpr int WIPE_FRAMES = 4;

  Shell(Ppu& p, tiles::Chr& chr, Band& band, Host& host) : p_(p), chr_(chr), band_(band), host_(host) {}

  void begin(int slot) {
    slot_ = slot;
    p_.reset();
    for (uint8_t b = 0; b < BANKS; ++b) p_.setBank(b, chr_.bank[b]);
    basePalettes(p_);
    p_.setSpritePalette(6, 0, m(0, VIOLET), m(2, CYAN), m(2, MAGENTA));  // liquid crystal (cycled)
    p_.setSpritePalette(7, 0, BLACK, m(1, GREY), WHITE);                 // the cracks
    inkTitle();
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
      if (kindOf(pressed_) == K_WHEEL) startKnob_ = band_.sim.tracks[groove::BASS].knob[indexOf(pressed_)];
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
      } else if (kindOf(pressed_) == K_LEVEL) {
        setLevelAt(x, ms);
      } else if (kindOf(pressed_) == K_WHEEL) {
        int v = startKnob_ + (startY_ - y) * 2;
        band_.sim.tracks[groove::BASS].knob[indexOf(pressed_)] = uint8_t(v < 0 ? 0 : (v > 255 ? 255 : v));
        dragged_ = true;
        edited(ms);
      }
    } else if (down_) {
      down_ = false;
      band_.touchSound(Band::UP, uint8_t(ty_ * 255 / SCREEN_H));
      if (screen_ == START && !wipe_) {
        for (int t = 0; t < Band::TRACKS; ++t) wake(t, ms);
        go(HOME);
      } else if (!dragged_ && !longDone_ && cracking_ < 0 && pressed_ != NONE_HIT && hit(tx_, ty_) == pressed_) {
        tap(pressed_, ms);
      }
      cracking_ = -1;
      pressed_ = NONE_HIT;
    }
  }

  // A frame (about 30 a second): time-driven things, then the screen drawn.
  void frame(uint32_t ms) {
    ++frames_;
    now_ = ms;
    const bool still = (tx_ - startX_) * (tx_ - startX_) + (ty_ - startY_) * (ty_ - startY_) <= STILL_PX * STILL_PX;
    if (down_ && cracking_ < 0 && !longDone_ && !dragged_ && still && screen_ != START && !wipe_ && !repeats(pressed_) &&
        kindOf(pressed_) != K_LEVEL && kindOf(pressed_) != K_WHEEL && ms - downMs_ >= CRACK_MS)
      breakScreen(tx_, ty_);
    if (down_ && repeats(pressed_) && ms - downMs_ >= LONG_MS && ms - lastRepeat_ >= REPEAT_MS) {
      lastRepeat_ = ms;
      tap(pressed_, ms);
    }
    if (keepPending_ && ms - editedMs_ >= KEEP_MS) keepPending_ = false, host_.keep(band_.sim, slot_);
    if (ringAge_ < 99) ++ringAge_;
    touchRing(p_, 0, ringX_, ringY_, down_ ? 0 : ringAge_);
    if (screen_ != START)
      for (int t = 0; t < Band::TRACKS; ++t) band_.setOpen(t, openUntil(t));
    drawCracks();
    if (whiteout_ > 0) p_.setFade(int8_t(--whiteout_ ? 3 : 0));
    if (wipe_) stepWipe();
    else draw(0);
    if (screen_ != START) statusBar(p_, chr_, 0, status());
  }

private:
  // --- hit targets: a kind and an index ---
  enum Kind : int { K_NONE = 0, K_CARD, K_SOFT, K_STEP, K_SOUND, K_LEVEL, K_MUTE, K_DEMO, K_CLEAR, K_ROW, K_MINUS, K_PLUS, K_TEST, K_KEY, K_WHEEL, K_PAGE };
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
  static int cardY(int i) { return 7 + (i / 3) * 10; }
  // An app screen's step i: its column. Lane l: its row.
  static int stepX(int i) { return 7 + i + i / 4; }
  static int laneY(int l) { return 8 + l * 2; }

  int hit(int x, int y) const {
    const int cx = x / TILE, cy = y / TILE;
    if (cy >= BAR_ROW) return id(K_SOFT, barButton(x));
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
      case ABOUT:
        if (cy >= 31 && cy < 35 && cx >= 7 && cx < 23) return id(K_TEST, 0);
        return NONE_HIT;
      case groove::BASS:
        return phoneHit(cx, cy);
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
        if (cy >= 34 && cy < 37) return id(cx < 15 ? K_DEMO : K_CLEAR, 0);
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
        else if (i == 0 && screen_ != HOME) go(screen_ == ABOUT ? OPTIONS : HOME);
        else if (i == 2 && screen_ == OPTIONS) loaded_ = 0, saved_ = host_.saveSim(slot_, sim) ? 45 : -45;
        else if (i == 2 && screen_ == HOME) goToSleep();
        else if (i == 2 && screen_ == groove::BASS) call(ms);
        return;
      case K_PAGE:
        phonePage_ ^= 1;
        return;
      case K_CARD:
        wake(i, ms);
        go(i);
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
        if (host_.loadSim(slot_, sim)) band_.load(sim), loaded_ = 45;
        else loaded_ = -45;  // empty: the groove stays, SAVE puts it here
        break;
      }
      default: return;
    }
    s.clamp();
    edited(ms);
  }

  // --- screens ---
  void palettesFor(int screen) {
    if (screen != START) memphis(p_, BAR_PAL, APPS[OPTIONS_APP].face, APPS[OPTIONS_APP].accent);  // the bar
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
    } else if (screen == groove::BASS) {
      memphis(p_, 1, m(1, TEAL), m(2, AMBER));
      memphis(p_, 2, m(1, MAGENTA), m(2, CYAN));
      memphis(p_, 3, m(1, ORANGE), m(2, VIOLET));
      memphis(p_, 4, m(0, VIOLET), m(2, MAGENTA));                   // * 0 #, the sounds
      p_.setBgPalette(5, m(2, LCD), m(1, LCD), m(3, LCD), m(0, LCD));  // the LCD
      memphis(p_, 6, m(2, MAGENTA), m(2, AMBER));                    // a key down, the sound chosen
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

  void draw(int ox) { drawScreen(screen_, ox); }

  void drawScreen(int screen, int ox) {
    switch (screen) {
      case START: drawStart(ox); break;
      case HOME: drawHome(ox); break;
      case groove::BASS: drawPhone(ox); break;
      case OPTIONS: drawOptions(ox); break;
      case ABOUT: drawAbout(ox); break;
      default: drawApp(screen, ox); break;
    }
  }

  bool isPressed(int h) const { return down_ && pressed_ == h && !dragged_; }

  void drawHome(int ox) {
    const groove::Settings& s = band_.sim.settings;
    block(p_, F, ox + 1, 2, 28, 5, 0);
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
      const uint8_t pal = uint8_t(1 + i);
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
      memphis(p_, pal, face, APPS[i].accent);
      block(p_, F, cx, cy, 9, 10, pal, isPressed(id(K_CARD, i)) || (down_ && pressed_ == id(K_CARD, i) && dragged_));
      mc::ppu::block(p_, F, cx + 3, cy + 2, 3, 3, T::icon(i), pal);
      textCentered(p_, F, cx, 9, cy + 6, APPS[i].name, pal, true);
      p_.fill(F, cx + 1, cy + 8, 7, 1, cell(' ', pal));
      if (asleep) textCentered(p_, F, cx, 9, cy + 8, "Z Z Z", pal, true);
      else if (muted) textCentered(p_, F, cx, 9, cy + 8, "MUTE", pal, true);
      else if (track) meter(p_, F, cx + 1, cy + 8, 7, band_.sim.tracks[i].level * 56 / 64, T::METER, pal);
    }
    keys(ox, "", band_.sleeping() ? "Z Z Z" : "SLEEP");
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
    p_.fill(F, ox, 33, COLS, 1, 0);
    block(p_, F, ox + 1, 34, 13, 3, 4, isPressed(id(K_DEMO, 0)));
    textCentered(p_, F, ox + 1, 12, 35, "DEMO", 4, true);
    block(p_, F, ox + 15, 34, 14, 3, 4, isPressed(id(K_CLEAR, 0)));
    textCentered(p_, F, ox + 15, 13, 35, "CLEAR", 4, true);
    keys(ox, "BACK", "");
  }

  static const char* soundName(groove::Role r, uint8_t sound) {
    const uint8_t preset = groove::soundPreset(r, sound % 3);
    return r == groove::DRUMS ? mc::chip::RHYTHM_PRESET_NAMES[preset] : mc::chip::MELODY_PRESET_NAMES[preset];
  }

  void drawOptions(int ox) {
    const groove::Settings& s = band_.sim.settings;
    block(p_, F, ox + 1, 2, 28, 35, 0);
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
      static const char* const LABELS[ROW_COUNT] = {"TEMPO", "SWING", "KEY", "SCALE", "CHORDS", "VOLUME", "CALLS", "SIM", "ABOUT + TEST"};
      if (sel) {
        p_.put(F, ox + 3, y, cell(T::ARROW_L, pal));
        p_.put(F, ox + 26, y, cell(T::ARROW_R, pal));
      }
      text(p_, F, ox + (sel ? 5 : 3), y, LABELS[i], pal, sel);
      textRight(p_, F, ox + (sel ? 25 : 27), y, b, sel ? 1 : 3, sel);
      if (i == ROW_SIM && (loaded_ || saved_)) {
        const int n = loaded_ ? loaded_ : saved_;
        const char* note = loaded_ > 0 ? "LOADED" : (loaded_ < 0 ? "EMPTY" : (saved_ > 0 ? "SAVED" : "NOT SAVED"));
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
    keys(ox, "BACK", "SAVE");
  }

  static void volumeText(uint8_t v, char* b) {
    int num = v, den = 64;
    while (num % 2 == 0 && den > 1) num /= 2, den /= 2;
    if (den == 1) snprintf(b, 24, "%d", num);
    else snprintf(b, 24, "%d/%d", num, den);
  }

  void drawAbout(int ox) {
    block(p_, F, ox + 1, 2, 28, 35, 0);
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

  // --- the phone: a bassline dialed ---
  // Digits are steps (1-9 scale degrees over the bar's chord, 0 a rest), * accents the step before,
  // # slides into it; CALL loops the number as the 16-step pattern (repeated to fill). The wheels
  // page sets the bass's cutoff, resonance, envelope and decay (the track's knobs).
  static constexpr const char* KEYS = "123456789*0#";
  static constexpr int DIAL_MAX = 48;

  static int keyX(int k) { return 2 + (k % 3) * 9; }
  static int keyY(int k) { return 11 + (k / 3) * 6; }
  static int wheelX(int w) { return 1 + w * 7; }

  int phoneHit(int cx, int cy) const {
    if (cy >= 2 && cy <= 10) return cx >= 20 ? id(K_PAGE, 0) : NONE_HIT;
    if (phonePage_ == 0) {
      for (int k = 0; k < 12; ++k)
        if (cx >= keyX(k) && cx < keyX(k) + 8 && cy >= keyY(k) && cy < keyY(k) + 6) return id(K_KEY, k);
      return NONE_HIT;
    }
    if (cy >= 12 && cy < 28 && cx >= 1 && cx < 29) return id(K_WHEEL, (cx - 1) / 7);
    if (cy >= 29 && cy < 33) return id(K_SOUND, cx / 10);
    return NONE_HIT;
  }

  // A step's value from a group of the number: a digit, then any * and #.
  static uint8_t stepValue(char digit, bool accent, bool slide) {
    const uint8_t d = uint8_t(digit - '0');
    if (!d) return 0;
    return uint8_t(d | (accent ? 0x80 : 0) | (slide ? 0x40 : 0));
  }

  void dialFromPattern() {
    int n = 0;
    for (uint8_t v : band_.sim.tracks[groove::BASS].pattern) {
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

  void keyDown(int k, uint32_t ms) {
    const char key = KEYS[k];
    if (!dialing_) dial_[0] = 0, dialing_ = true;  // a new number
    int n = int(strlen(dial_));
    const bool digit = key >= '0' && key <= '9';
    if (digit && dialSteps() >= 16) return;
    if (!digit && (n == 0 || n >= DIAL_MAX)) return;  // a modifier needs a step before it
    if (n >= DIAL_MAX) return;
    dial_[n++] = key, dial_[n] = 0;
    // the step as it now stands, heard at once
    int start = n - 1;
    while (start > 0 && !(dial_[start] >= '0' && dial_[start] <= '9')) --start;
    bool accent = false, slide = false;
    for (int i = start + 1; i < n; ++i) accent |= dial_[i] == '*', slide |= dial_[i] == '#';
    band_.preview(groove::BASS, stepValue(dial_[start], accent, slide));
    (void)ms;
  }

  // CALL: the number dialed becomes the pattern, looped to fill 16 steps.
  void call(uint32_t ms) {
    uint8_t steps[16];
    int n = 0;
    for (int i = 0; dial_[i] && n < 16; ++i) {
      if (dial_[i] < '0' || dial_[i] > '9') continue;
      bool accent = false, slide = false;
      for (int j = i + 1; dial_[j] && !(dial_[j] >= '0' && dial_[j] <= '9'); ++j) accent |= dial_[j] == '*', slide |= dial_[j] == '#';
      steps[n++] = stepValue(dial_[i], accent, slide);
    }
    if (!n) return;
    uint8_t* pat = band_.sim.tracks[groove::BASS].pattern;
    for (int i = 0; i < 16; ++i) pat[i] = steps[i % n];
    dialing_ = false;
    callFlash_ = 20;
    edited(ms);
  }

  void drawPhone(int ox) {
    const groove::Track& tr = band_.sim.tracks[groove::BASS];
    if (!dialInit_) dialFromPattern(), dialInit_ = true;
    // the LCD
    mc::ppu::frame(p_, F, ox + 1, 2, 28, 9, T::INSET, 5);
    p_.fill(F, ox + 2, 3, 26, 7, cell(' ', 5));
    char b[32];
    snprintf(b, sizeof b, "%.12s", soundName(groove::BASS, tr.sound));
    text(p_, F, ox + 2, 3, phonePage_ ? "WHEELS" : (dialing_ ? "DIALING" : (callFlash_ ? "CALLING" : "LOOPING")), 5);
    textRight(p_, F, ox + 27, 3, phonePage_ ? "< DIAL" : "WHEELS >", 5);
    if (callFlash_) --callFlash_;
    if (phonePage_ == 0) {
      const int n = int(strlen(dial_)), from = n > 12 ? n - 12 : 0;
      for (int i = from; i < n; ++i) look::big(p_, F, ox + 2 + (i - from) * 2, 4, dial_[i], 5);
    } else {
      text(p_, F, ox + 2, 5, b, 5);
    }
    const int now = int(band_.step() % 16);
    for (int i = 0; i < 16; ++i) {
      const uint8_t v = tr.pattern[i];
      const uint16_t t = (v & 0x3F) ? ((v & 0x80) ? T::STEP_ACCENT : T::STEP_ON) : T::STEP_OFF;
      p_.put(F, ox + 2 + i + i / 4, 7, cell(i == now ? T::STEP_NOW : t, 5));
    }
    snprintf(b, sizeof b, "%s %s", groove::KEY_NAMES[band_.sim.settings.key], phonePage_ ? "" : "");
    char chord[8];
    groove::chordName(band_.sim.settings, band_.sim.settings.loop.bar[(band_.step() / 16) % groove::LOOP_BARS], chord);
    textRight(p_, F, ox + 27, 7, chord, 5);
    text(p_, F, ox + 2, 9, phonePage_ ? "DRAG A WHEEL UP OR DOWN" : (dialing_ ? "CALL LOOPS THE NUMBER" : "DIGITS ARE NOTES, 0 A REST"), 5);
    p_.fill(F, ox, 11, COLS, 26, 0);
    if (phonePage_ == 0) {
      static const char* const letters[12] = {"ROOT", "2ND", "3RD", "4TH", "5TH", "6TH", "7TH", "OCT", "9TH", "ACCENT", "REST", "SLIDE"};
      for (int k = 0; k < 12; ++k) {
        const int x = ox + keyX(k), y = keyY(k);
        const bool down = down_ && pressed_ == id(K_KEY, k) && cracking_ < 0;
        const uint8_t pal = down ? 6 : (k >= 9 ? 4 : uint8_t(1 + k % 3));
        block(p_, F, x, y, 8, 6, pal, down);
        p_.fill(F, x + 1, y + 1, 6, 4, cell(' ', pal));
        look::big(p_, F, x + 3, y + 1, KEYS[k], pal);
        textCentered(p_, F, x + 1, 6, y + 4, letters[k], pal);
      }
    } else {
      static const char* const names[groove::KNOBS] = {"CUT", "RESO", "ENV", "DECAY"};
      for (int w = 0; w < groove::KNOBS; ++w) {
        const int x = ox + wheelX(w);
        const uint8_t pal = uint8_t(1 + w % 4);
        const bool held = down_ && pressed_ == id(K_WHEEL, w);
        block(p_, F, x, 12, 7, 16, pal, held);
        p_.fill(F, x + 1, 13, 5, 13, cell(' ', pal));
        textCentered(p_, F, x + 1, 5, 14, names[w], pal, true);
        const int v = (tr.knob[w] * 100) >> 8;  // 0..99, the preset at 50
        look::big(p_, F, x + 1, 17, char('0' + v / 10), pal);
        look::big(p_, F, x + 3, 17, char('0' + v % 10), pal);
        meter(p_, F, x + 1, 21, 5, tr.knob[w] * 40 / 255, T::METER, pal);
        p_.put(F, x + 3, 23, cell(T::ARROW_R, pal, 0));
      }
      for (int k = 0; k < 3; ++k) {
        const int x = ox + 1 + k * 10;
        const bool sel = tr.sound % 3 == k;
        const uint8_t pal = sel ? 6 : 4;
        block(p_, F, x, 29, 9, 4, pal, isPressed(id(K_SOUND, k)));
        p_.fill(F, x + 1, 30, 7, 2, cell(' ', pal));
        snprintf(b, sizeof b, "%.6s", soundName(groove::BASS, uint8_t(k)));
        textCentered(p_, F, x + 1, 7, 30, b, pal, true);
        snprintf(b, sizeof b, "%d", k + 1);
        textCentered(p_, F, x + 1, 7, 31, b, pal, true);
      }
    }
    keys(ox, "BACK", phonePage_ == 0 ? (dialing_ ? "CALL" : "REDIAL") : "");
  }

  // The button bar: left and right as given, the middle HOME (none on home), or FIX SCREEN while
  // the glass is broken.
  void keys(int ox, const char* left, const char* right) {
    const char* middle = cracks() ? "FIX SCREEN" : (screen_ == HOME && !wipe_ ? "" : "HOME");
    const int pressed = down_ && kindOf(pressed_) == K_SOFT && cracking_ < 0 ? indexOf(pressed_) : -1;
    buttonBar(p_, ox, left, middle, right, pressed);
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
  struct Crack {
    bool on = false;
    int16_t x = 0, y = 0;            // the impact
    int16_t dx[DROPS], dy[DROPS];  // liquid crystal squeezed out, in screen pixels
    uint8_t drops = 0, born = 0;
    int16_t lastX = 0, lastY = 0;
  };

  void breakScreen(int x, int y) {
    int c = -1;
    for (int i = 0; i < CRACKS && c < 0; ++i)
      if (!crack_[i].on) c = i;
    if (c < 0) c = int(oldest_), oldest_ = uint8_t((oldest_ + 1) % CRACKS);  // all broken: the oldest breaks anew
    Crack& k = crack_[c];
    k = Crack();
    k.on = true, k.x = int16_t(x), k.y = int16_t(y), k.lastX = k.x, k.lastY = k.y, k.born = uint8_t(frames_);
    k.dx[0] = k.x, k.dy[0] = k.y, k.drops = 1;
    cracking_ = c;
    longDone_ = true;
    Glitch::Slot& g = band_.glitch.slot[c];
    g.x = 128, g.y = 128, g.on = 1;
    band_.touchSound(Band::CRACK, uint8_t(y * 255 / SCREEN_H));
    whiteout_ = 3;  // the glass flashes as it breaks
  }

  // The finger dragged around a crack: its XY pad, and the crystal squeezed out along the way.
  void squeeze(int c, int x, int y) {
    Crack& k = crack_[c];
    auto pad = [](int d) { d = 128 + d * 2; return uint8_t(d < 0 ? 0 : (d > 255 ? 255 : d)); };
    band_.glitch.slot[c].x = pad(x - k.x);
    band_.glitch.slot[c].y = pad(k.y - y);  // up is more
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
      const Crack& k = crack_[c];
      const uint8_t base = uint8_t(CRACK_SPRITE + c * 16);
      if (!k.on) continue;
      auto put = [&](uint8_t i, int x, int y, uint16_t tile, uint8_t pal, uint8_t flags) {
        Sprite& s = p_.sprite(uint8_t(base + i));
        s.x = int16_t(x), s.y = int16_t(y), s.tile = tile, s.pal = pal, s.flags = flags;
      };
      // the drops first, so the glass lies over them
      const int age = uint8_t(frames_ - k.born);
      for (int d = 0; d < DROPS; ++d) {
        if (d >= k.drops) {
          put(uint8_t(5 + d), 0, 0, 0, 6, S_HIDDEN);
          continue;
        }
        const bool big = d == 0 ? age > 8 : (d % 2 == 0);
        put(uint8_t(5 + d), k.dx[d] - (big ? 8 : 4), k.dy[d] - (big ? 8 : 4) + (d == 0 ? 0 : (age / 8) % 2), big ? T::SPR_BLOB : T::SPR_DROP,
            6, uint8_t(big ? S_BIG : 0));
      }
      put(0, k.x - 8, k.y - 8, T::SPR_CRACK, 7, S_BIG);
      put(1, k.x + 4, k.y + 4, T::SPR_CRACK_ARM, 7, S_BIG);
      put(2, k.x - 20, k.y + 4, T::SPR_CRACK_ARM, 7, S_BIG | S_HFLIP);
      put(3, k.x + 4, k.y - 20, T::SPR_CRACK_ARM, 7, S_BIG | S_VFLIP);
      put(4, k.x - 20, k.y - 20, T::SPR_CRACK_ARM, 7, S_BIG | S_HFLIP | S_VFLIP);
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
    return StatusLine{key_, s.bpm, int((step / 16) % 4) + 1, int((step / 4) % 4) + 1, level_, host_.load()};
  }

  // --- changing screens ---
  void go(int screen) {
    if (wipe_) return;
    next_ = screen;
    wipe_ = 1;
    p_.hideSprites(1, CRACK_SPRITE);  // the cracks stay: the glass is broken, not the app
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
  int screen_ = HOME, next_ = HOME, slot_ = 0, row_ = ROW_TEMPO;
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
  bool dialing_ = false, dialInit_ = false;
  int phonePage_ = 0, startKnob_ = 0, callFlash_ = 0;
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
