#pragma once
// What every app sounds like and what its controls do to that sound, in one table: an app's three
// sounds (the chip presets its own: more of the chip than ChipCell's factory set, an app's
// character), and its macros, each control turning several of the sound's parameters at once
// (mc::chip::Macro):
//
//   knobs    the track's four knobs, the app's own controls (the phone's pads, the arcade's
//            gauges, the dance's LIGHTS and SMOKE, the planes' THROTTLE and FLAPS); a knob that is
//            the game's (the lab's wheels, the jets' flight) has none
//   slides   the lab's Tesla coils
//   antenna  a hand near the wire on GPIO27 (0 none .. 1 touching): each app its own effect,
//            pitch bending like a theremin where the app plays a line
//   crack    the app's screen broken (how far its cracks are open): its own voice breaking up
//            too, on top of the effect on the whole mix
//
// and which effect on the mix each third of its screen's glass breaks into (glitch.h), tuned per
// app. The phone's DTMF line, the modem's line and the office's machines are synths of their own
// (line.h, dialup.h, foley.h): their antenna and crack push the track's knobs instead. Pure.
#include <cstdint>

#include <microcell/chip/macro.h>
#include <microcell/groove/tracks.h>

#include "glitch.h"

namespace cellphone::sounds {

using namespace mc::chip;
namespace groove = mc::groove;

struct Sound {
  Preset preset;                       // the base (a melody preset, or a rhythm kit for the lab)
  Macro knob[groove::KNOBS];           // what each knob turns (no name: the knob is the game's)
  Macro slide[groove::Track::SLIDES];  // the lab's coils
  Macro antenna, crack;                // one-sided
};
// A crack's effect: its kind and where its XY pad starts (128 the middle).
struct CrackFx {
  uint8_t kind, x, y;
};
struct App {
  const char* name;
  Sound sound[3];
  CrackFx crack[3];  // a crack in the left, middle, right third of the screen's glass
  // the own synths' knobs pushed by the antenna and by a crack (+-, at full)
  int16_t antennaKnob[2], crackKnob[2];
};

// Macro slots in a track's patch.
enum Slot : uint8_t { KNOB0 = 0, SLIDE0 = 4, ANTENNA = 6, CRACK = 7, SLOTS };

static constexpr uint8_t R(RhythmParam p) { return uint8_t(RHYTHM_TARGET + p); }
static constexpr Macro NONE = {};

// The phone's three lines: TONE (cutoff, resonance) and RING (envelope, decay) are the DIALTONE pads.
static const Macro PHONE_KNOBS[groove::KNOBS] = {
    {"CUTOFF", true, {{MP_CUTOFF, 0.45f}, {T_TONE, 0.3f}}},
    {"RESONANCE", true, {{MP_RESONANCE, 0.45f}, {MP_DUTY, -0.12f}}},
    {"ENVELOPE", true, {{MP_FILTER_ENV, 0.9f}, {MP_SWEEP, 5}}},
    {"DECAY", true, {{MP_DECAY, 30}, {MP_RELEASE, 8}, {MP_SUSTAIN, -5}}},
};
static const Macro THEREMIN = {"THEREMIN", false, {{T_BEND, 12}}};

// The arcade's gauges, written by the game: LAMP (knob 0) the light left in the lamp, BUGS (knob 1)
// how near the bugs are, AIR (knob 3) the air left.
static const Macro ARCADE_KNOBS[groove::KNOBS] = {
    {"LAMP", true, {{MP_CUTOFF, 0.4f}, {T_TONE, 0.5f}, {MP_ATTACK, -4}}},
    {"BUGS", true, {{T_MOTION, 0.9f}, {MP_PWM_RATE, 3}, {MP_VIB_DEPTH, 0.35f}}},
    {},
    {"AIR", true, {{MP_RELEASE, 25}, {MP_DECAY, 20}, {MP_SUSTAIN, 4}}},
};

// The dance floor's LIGHTS (knob 0) and SMOKE (knob 3).
static const Macro DANCE_KNOBS[groove::KNOBS] = {
    {"LIGHTS", true, {{MP_CUTOFF, 0.5f}, {T_TONE, 0.6f}, {MP_DUTY, 0.1f}}},
    {},
    {},
    {"SMOKE", true, {{MP_RELEASE, 30}, {MP_ATTACK, 5}, {MP_VIB_DEPTH, 0.4f}, {MP_DETUNE, 10}}},
};

// The planes' THROTTLE (knob 0) and FLAPS (knob 1), each plane its own; knobs 2 and 3 are the
// flight (the arp's shape and span, read by the groove).
//   PROP    THROTTLE revs the engine (the pulse wobbling faster and deeper, the arpeggio faster),
//           FLAPS down darken it
//   JET     THROTTLE spools up (each note sweeps up, faster), FLAPS whistle (resonance, darker)
//   ROCKET  THROTTLE burns (crushed, rougher, faster), FLAPS swoop (glide and vibrato)
static const Macro PROP_KNOBS[2] = {
    {"THROTTLE", true, {{MP_PWM_DEPTH, 0.3f}, {MP_PWM_RATE, 7.5f}, {MP_DECAY, 10}, {MP_ARP_SPEED, -1}}},
    {"FLAPS", true, {{MP_CUTOFF, -0.35f}}},
};
static const Macro JET_KNOBS[2] = {
    {"THROTTLE", true, {{MP_SWEEP, 6}, {MP_SWEEP_TIME, -9}, {MP_ARP_SPEED, -1}}},
    {"FLAPS", true, {{MP_RESONANCE, 0.37f}, {MP_CUTOFF, -0.25f}}},
};
static const Macro ROCKET_KNOBS[2] = {
    {"THROTTLE", true, {{MP_CRUSH, 0.35f}, {MP_ARP_SPEED, -1}, {T_TONE, 0.3f}}},
    {"FLAPS", true, {{MP_GLIDE, 0.12f}, {MP_VIB_DEPTH, 0.4f}}},
};
static const Macro AFTERBURNER = {"AFTERBURNER", false, {{T_BEND, 7}, {MP_SWEEP, 8}, {MP_ARP_SPEED, -2}}};
static const Macro DIVE = {"DIVE", false, {{MP_SWEEP, -12}, {MP_SWEEP_TIME, 10}, {MP_CRUSH, 0.4f}}};

// The lab's coils: the left one's charge, the right one's hold, each cartridge its own way.
static const Macro STATIC_CHARGE = {"STATIC", false, {{R(RP_PITCH), 10}, {R(RP_SNAP), 0.8f}, {R(RP_TONE_NOISE), 0.4f}}};
static const Macro MELTDOWN = {"MELTDOWN", false, {{R(RP_CRUSH), 0.7f}, {R(RP_DECAY), -0.5f}, {R(RP_PITCH), -7}}};

// Shorthands for a sound's macros.
#define KNOBS4(k) {k[0], k[1], k[2], k[3]}
#define NO_KNOBS {NONE, NONE, NONE, NONE}
#define NO_SLIDES {NONE, NONE}

// Indexed by groove::Role.
static const App APPS[groove::ROLE_COUNT] = {
    // BASS: the phone. Sound 0 is the phone's own DTMF line (line.h); the chip's preset is unused.
    {"PHONE",
     {{{"DTMF Line", {}}, KNOBS4(PHONE_KNOBS), NO_SLIDES, THEREMIN, NONE},
      {{"Rotary", {{MP_PLAY_MODE, PLAY_MONO}, {MP_WAVE, SAW}, {MP_DECAY, 18}, {MP_SUSTAIN, 7}, {MP_RELEASE, 4}, {MP_FILTER, FILTER_LP},
                   {MP_CUTOFF, 0.3f}, {MP_RESONANCE, 0.65f}, {MP_FILTER_ENV, 0.45f}, {MP_GLIDE, 0.05f}}},
       KNOBS4(PHONE_KNOBS), NO_SLIDES, THEREMIN,
       {"BAD LINE", false, {{MP_CUTOFF, -0.4f}, {MP_RESONANCE, 0.3f}, {MP_CRUSH, 0.4f}}}},
      {{"Pager", {{MP_PLAY_MODE, PLAY_MONO}, {MP_WAVE, TRIANGLE}, {MP_DECAY, 0}, {MP_SUSTAIN, 15}, {MP_RELEASE, 2},
                  {MP_SWEEP, 12}, {MP_SWEEP_TIME, 2}, {MP_FILTER, FILTER_LP}, {MP_CUTOFF, 0.55f}, {MP_LEVEL, 0.95f}, {MP_GLIDE, 0.05f}}},
       KNOBS4(PHONE_KNOBS), NO_SLIDES, THEREMIN,
       {"BAD LINE", false, {{MP_WAVE, -1}, {MP_CRUSH, 0.6f}, {MP_SWEEP, -6}}}}},
     {{Glitch::FILTER, 40, 160}, {Glitch::WARBLE, 100, 120}, {Glitch::CRUSH, 90, 60}},
     {0, 0},
     {0, 0}},
    // CHORDS: the arcade. Its gems pick the sound: the pad, the arpeggio, the stab.
    {"ARCADE",
     {{{"Glow Pad", {{MP_DUTY, 0.3f}, {MP_PWM_DEPTH, 0.35f}, {MP_PWM_RATE, 0.8f}, {MP_ATTACK, 8}, {MP_DECAY, 20}, {MP_SUSTAIN, 12},
                     {MP_RELEASE, 20}, {MP_FILTER, FILTER_LP}, {MP_CUTOFF, 0.55f}, {MP_RESONANCE, 0.25f}, {MP_VIB_DEPTH, 0.15f}, {MP_VIB_DELAY, 30}}},
       KNOBS4(ARCADE_KNOBS), NO_SLIDES,
       {"TORCH", false, {{T_MOTION, 1}, {MP_CUTOFF, 0.3f}, {MP_DETUNE, 20}}},
       {"GLITCH", false, {{MP_CRUSH, 0.6f}, {MP_MOD, 1}, {MP_MOD_PITCH, 5}}}},
      {{"Gem Arp", {{MP_PLAY_MODE, PLAY_CHORD_ARP}, {MP_DUTY, 0.35f}, {MP_ARP_SPEED, 1}, {MP_SUSTAIN, 12}, {MP_RELEASE, 8}, {MP_PWM_DEPTH, 0.2f},
                    {MP_PWM_RATE, 1.5f}, {MP_FILTER, FILTER_LP}, {MP_CUTOFF, 0.7f}, {MP_RESONANCE, 0.3f}}},
       KNOBS4(ARCADE_KNOBS), NO_SLIDES,
       {"TORCH", false, {{T_MOTION, 0.8f}, {MP_CUTOFF, 0.25f}, {MP_ARP_SPEED, 2}}},
       {"GLITCH", false, {{MP_CRUSH, 0.6f}, {MP_MOD, 3}}}},
      {{"Rock Stab", {{MP_PLAY_MODE, PLAY_UNISON}, {MP_DUTY, 0.5f}, {MP_ARP, 2}, {MP_ARP_SPEED, 2}, {MP_DETUNE, 15}, {MP_DECAY, 10},
                      {MP_SUSTAIN, 6}, {MP_RELEASE, 8}, {MP_FILTER, FILTER_LP}, {MP_CUTOFF, 0.65f}, {MP_FILTER_ENV, 0.3f}}},
       KNOBS4(ARCADE_KNOBS), NO_SLIDES,
       {"TORCH", false, {{T_MOTION, 1}, {MP_DETUNE, 25}, {MP_CUTOFF, 0.25f}}},
       {"GLITCH", false, {{MP_CRUSH, 0.7f}, {MP_MOD, 2}, {MP_MOD_PITCH, 7}}}}},
     {{Glitch::CRUSH, 180, 90}, {Glitch::STUTTER, 128, 200}, {Glitch::RING, 120, 150}},
     {0, 0},
     {0, 0}},
    // DRUMS: the lab. Its cartridges are the machine's moods, each a kit tuned its own way (and
    // painted its own way, lab.h): STEAM, TESLA, ACID.
    {"LAB",
     {{{"Steam", {{R(RP_KIT), 0}, {R(RP_PITCH), -3}, {R(RP_DECAY), 0.25f}, {R(RP_NOISE_COLOR), -0.3f}}},
       NO_KNOBS,
       {{"CHARGE", true, {{R(RP_PITCH), 12}, {T_PUNCH, 0.5f}}}, {"HOLD", true, {{R(RP_DECAY), 1}, {T_LENGTH, 0.4f}}}},
       STATIC_CHARGE, MELTDOWN},
      {{"Tesla", {{R(RP_KIT), 3}, {R(RP_SNAP), 1.4f}, {R(RP_TONE_NOISE), 0.7f}, {R(RP_PITCH), 4}, {R(RP_DECAY), -0.1f}}},
       NO_KNOBS,
       {{"CHARGE", true, {{R(RP_PITCH), 12}, {R(RP_SNAP), 0.6f}}}, {"HOLD", true, {{R(RP_DECAY), 1}, {R(RP_TONE_NOISE), -0.3f}}}},
       STATIC_CHARGE, MELTDOWN},
      {{"Acid", {{R(RP_KIT), 5}, {R(RP_CRUSH), 0.45f}, {R(RP_DECAY), -0.15f}, {R(RP_NOISE_COLOR), 0.5f}, {R(RP_SNAP), 1.2f}}},
       NO_KNOBS,
       {{"CHARGE", true, {{R(RP_PITCH), 12}, {R(RP_NOISE_COLOR), 0.5f}}}, {"HOLD", true, {{R(RP_DECAY), 1}, {R(RP_CRUSH), 0.3f}}}},
       STATIC_CHARGE, MELTDOWN}},
     {{Glitch::STUTTER, 160, 220}, {Glitch::CRUSH, 200, 140}, {Glitch::RING, 60, 180}},
     {0, 0},
     {0, 0}},
    // MELODY: the dance. The better the dancer, the lusher the lead (Band::setLush).
    {"DANCE",
     {{{"Disco Lead", {{MP_DUTY, 0.25f}, {MP_DECAY, 20}, {MP_SUSTAIN, 9}, {MP_RELEASE, 8}, {MP_VIB_DEPTH, 0.35f}, {MP_VIB_DELAY, 18},
                       {MP_FILTER, FILTER_LP}, {MP_CUTOFF, 0.75f}}},
       KNOBS4(DANCE_KNOBS), NO_SLIDES,
       {"THEREMIN", false, {{T_BEND, 12}, {MP_VIB_DEPTH, 0.6f}}},
       {"SCRATCH", false, {{MP_SWEEP, -12}, {MP_SWEEP_TIME, 4}, {MP_CRUSH, 0.4f}}}},
      {{"Wave Lead", {{MP_WAVE, WAVETABLE}, {MP_WAVETABLE, 1}, {MP_DECAY, 16}, {MP_SUSTAIN, 10}, {MP_RELEASE, 6}, {MP_VIB_DEPTH, 0.2f},
                      {MP_VIB_DELAY, 20}, {MP_CRUSH, 0.2f}, {MP_FILTER, FILTER_LP}, {MP_CUTOFF, 0.8f}}},
       KNOBS4(DANCE_KNOBS), NO_SLIDES,
       {"THEREMIN", false, {{T_BEND, 12}, {MP_VIB_DEPTH, 0.5f}, {MP_WAVETABLE, 3}}},
       {"SCRATCH", false, {{MP_SWEEP, -12}, {MP_SWEEP_TIME, 4}, {MP_WAVETABLE, 4}}}},
      {{"Sync Lead", {{MP_PLAY_MODE, PLAY_MONO}, {MP_WAVE, SAW}, {MP_MOD, MOD_SYNC}, {MP_MOD_PITCH, 12}, {MP_SUSTAIN, 12}, {MP_RELEASE, 10},
                      {MP_GLIDE, 0.06f}, {MP_VIB_DEPTH, 0.3f}, {MP_VIB_DELAY, 20}, {MP_FILTER, FILTER_LP}, {MP_CUTOFF, 0.8f},
                      {MP_RESONANCE, 0.4f}, {MP_SWEEP, 7}, {MP_SWEEP_TIME, 8}}},
       KNOBS4(DANCE_KNOBS), NO_SLIDES,
       {"THEREMIN", false, {{T_BEND, 12}, {MP_MOD_PITCH, 10}}},
       {"SCRATCH", false, {{MP_SWEEP, -12}, {MP_SWEEP_TIME, 4}, {MP_CRUSH, 0.4f}}}}},
     {{Glitch::STUTTER, 100, 230}, {Glitch::FILTER, 90, 200}, {Glitch::WARBLE, 160, 200}},
     {0, 0},
     {0, 0}},
    // ARPS: the jets. Each plane's notes are fast chip arpeggios (an octave, a triad, a fifth
    // flickered at 60 Hz), THROTTLE faster still.
    {"JETS",
     {{{"Prop", {{MP_PLAY_MODE, PLAY_ECHO}, {MP_DUTY, 0.5f}, {MP_DECAY, 10}, {MP_SUSTAIN, 8}, {MP_RELEASE, 10}, {MP_ECHO_DELAY, 9},
                 {MP_ARP, 1}, {MP_ARP_SPEED, 2}, {MP_PWM_DEPTH, 0.15f}, {MP_PWM_RATE, 4}, {MP_FILTER, FILTER_LP}, {MP_CUTOFF, 0.6f}}},
       {PROP_KNOBS[0], PROP_KNOBS[1], NONE, NONE}, NO_SLIDES, AFTERBURNER, DIVE},
      {{"Jet", {{MP_DUTY, 0.5f}, {MP_MOD, MOD_RING}, {MP_MOD_PITCH, 6}, {MP_DECAY, 30}, {MP_SUSTAIN, 4}, {MP_RELEASE, 20}, {MP_VELOCITY, 0.8f},
                {MP_ARP, 3}, {MP_ARP_SPEED, 2}, {MP_SWEEP, 6}, {MP_SWEEP_TIME, 15}, {MP_FILTER, FILTER_LP}, {MP_CUTOFF, 0.65f}, {MP_RESONANCE, 0.2f}}},
       {JET_KNOBS[0], JET_KNOBS[1], NONE, NONE}, NO_SLIDES, AFTERBURNER, DIVE},
      {{"Rocket", {{MP_PLAY_MODE, PLAY_MONO}, {MP_DUTY, 0.5f}, {MP_SUSTAIN, 15}, {MP_RELEASE, 0}, {MP_BEND_STEPS, 1}, {MP_CRUSH, 0.65f},
                   {MP_VELOCITY, 0}, {MP_ARP, 2}, {MP_ARP_SPEED, 2}}},
       {ROCKET_KNOBS[0], ROCKET_KNOBS[1], NONE, NONE}, NO_SLIDES, AFTERBURNER, DIVE}},
     {{Glitch::RING, 200, 160}, {Glitch::CRUSH, 160, 120}, {Glitch::STUTTER, 64, 200}},
     {0, 0},
     {0, 0}},
    // NOISE: the modem, its own line (dialup.h): the antenna pushes the baud up and the encoding
    // denser; a crack makes the line noisier.
    {"MODEM",
     {{{"Clean", {}}, NO_KNOBS, NO_SLIDES, NONE, NONE},
      {{"Tuned", {}}, NO_KNOBS, NO_SLIDES, NONE, NONE},
      {{"Static", {}}, NO_KNOBS, NO_SLIDES, NONE, NONE}},
     {{Glitch::CRUSH, 220, 200}, {Glitch::RING, 200, 120}, {Glitch::STUTTER, 32, 160}},
     {120, 90},
     {-80, 127}},
    // OFFICE: its own machines (foley.h): the antenna raises the paper's pitch (static on the
    // copier glass), a crack smears the ink.
    {"OFFICE",
     {{{"Corner", {}}, NO_KNOBS, NO_SLIDES, NONE, NONE},
      {{"Open", {}}, NO_KNOBS, NO_SLIDES, NONE, NONE},
      {{"Cellar", {}}, NO_KNOBS, NO_SLIDES, NONE, NONE}},
     {{Glitch::WARBLE, 120, 180}, {Glitch::STUTTER, 128, 180}, {Glitch::FILTER, 60, 120}},
     {110, -40},
     {-60, 110}},
};

#undef KNOBS4
#undef NO_KNOBS
#undef NO_SLIDES

// Home and the shell's own screens: the whole band bends with a hand near; the glass breaks into
// the three classic effects.
static const Macro HOME_ANTENNA = {"BAND BEND", false, {{T_BEND, 12}}};
static const CrackFx HOME_CRACKS[3] = {{Glitch::STUTTER, 128, 128}, {Glitch::CRUSH, 128, 128}, {Glitch::FILTER, 128, 128}};

inline bool pitched(int role) {
  return role == groove::BASS || role == groove::CHORDS || role == groove::MELODY || role == groove::ARPS;
}
inline const Sound& soundOf(int role, uint8_t sound) { return APPS[role].sound[sound % 3]; }
inline const CrackFx* cracksOf(int screen) {
  return screen >= 0 && screen < groove::ROLE_COUNT ? APPS[screen].crack : HOME_CRACKS;
}

}  // namespace cellphone::sounds
