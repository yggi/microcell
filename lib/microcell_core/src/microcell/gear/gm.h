#pragma once
#include <cstddef>
#include <cstdint>

// General MIDI's names (families, patches), the GS drum kits and effect types the SAM2695 knows, and a
// GM drum kit's pad notes. Pure. Moved here from companion (devices/companion/src/gm_names.h).
namespace mc::gm {

constexpr const char* FAMILY_NAMES[16] = {
  "Piano", "ChromPerc", "Organ", "Guitar",
  "Bass", "Strings", "Ensemble", "Brass",
  "Reed", "Pipe", "SynthLead", "SynthPad",
  "SynthFX", "Ethnic", "Percuss", "SoundFX"
};

constexpr const char* REVERB_TYPES[8] = {
  "Room 1", "Room 2", "Room 3", "Hall 1",
  "Hall 2", "Plate", "Delay", "Pan Delay"
};

constexpr const char* CHORUS_TYPES[8] = {
  "Chorus 1", "Chorus 2", "Chorus 3", "Chorus 4",
  "FB Chorus", "Flanger", "Short Dly", "FB Delay"
};

constexpr const char* PATCH_NAMES[128] = {
  // 0-7 Piano
  "Grand Piano", "Bright Piano", "Elec Grand", "Honky-Tonk",
  "E.Piano 1", "E.Piano 2", "Harpsichord", "Clavinet",
  // 8-15 Chromatic Percussion
  "Celesta", "Glockenspiel", "Music Box", "Vibraphone",
  "Marimba", "Xylophone", "TubularBells", "Dulcimer",
  // 16-23 Organ
  "Drawbar Org", "Perc Organ", "Rock Organ", "Church Organ",
  "Reed Organ", "Accordion", "Harmonica", "Tango Accord",
  // 24-31 Guitar
  "Nylon Guitar", "Steel Guitar", "Jazz Guitar", "Clean Guitar",
  "Muted Guitar", "Overdrive Gt", "Dist Guitar", "Gt Harmonics",
  // 32-39 Bass
  "Acoustic Bs", "Finger Bass", "Pick Bass", "Fretless Bs",
  "Slap Bass 1", "Slap Bass 2", "Synth Bass 1", "Synth Bass 2",
  // 40-47 Strings
  "Violin", "Viola", "Cello", "Contrabass",
  "Trem Strings", "Pizz Strings", "Orch Harp", "Timpani",
  // 48-55 Ensemble
  "Strings 1", "Strings 2", "SynStrings 1", "SynStrings 2",
  "Choir Aahs", "Voice Oohs", "Synth Voice", "Orch Hit",
  // 56-63 Brass
  "Trumpet", "Trombone", "Tuba", "MutedTrumpet",
  "French Horn", "Brass Sect", "SynthBrass 1", "SynthBrass 2",
  // 64-71 Reed
  "Soprano Sax", "Alto Sax", "Tenor Sax", "Baritone Sax",
  "Oboe", "English Horn", "Bassoon", "Clarinet",
  // 72-79 Pipe
  "Piccolo", "Flute", "Recorder", "Pan Flute",
  "Blown Bottle", "Shakuhachi", "Whistle", "Ocarina",
  // 80-87 Synth Lead
  "Square Lead", "Saw Lead", "Calliope", "Chiff Lead",
  "Charang", "Voice Lead", "Fifths Lead", "Bass + Lead",
  // 88-95 Synth Pad
  "New Age Pad", "Warm Pad", "Polysynth", "Choir Pad",
  "Bowed Pad", "Metallic Pad", "Halo Pad", "Sweep Pad",
  // 96-103 Synth Effects
  "FX Rain", "FXSoundtrack", "FX Crystal", "FXAtmosphere",
  "FXBrightness", "FX Goblins", "FX Echoes", "FX Sci-Fi",
  // 104-111 Ethnic
  "Sitar", "Banjo", "Shamisen", "Koto",
  "Kalimba", "Bagpipe", "Fiddle", "Shanai",
  // 112-119 Percussive
  "Tinkle Bell", "Agogo", "Steel Drums", "Woodblock",
  "Taiko Drum", "Melodic Tom", "Synth Drum", "Rev Cymbal",
  // 120-127 Sound Effects
  "Fret Noise", "Breath Noise", "Seashore", "Bird Tweet",
  "Telephone", "Helicopter", "Applause", "Gunshot"
};

// Verified Dream SAM2695 ROM Drum Kits (MIDI Ch 10 Program Change, 0-indexed)
constexpr uint8_t DRUM_KITS[5] = {0, 16, 40, 48, 127};
constexpr size_t DRUM_KIT_COUNT = sizeof(DRUM_KITS) / sizeof(DRUM_KITS[0]);

inline const char* drumKitName(uint8_t prog) {
  switch (prog) {
    case 0:   return "Standard Kit";
    case 16:  return "Power Kit";
    case 40:  return "Brush Kit";
    case 48:  return "OrchestraKit";
    case 127: return "CM-64/32 Kit";
    default:  return "Standard Kit";
  }
}

inline uint8_t drumKitIndex(uint8_t prog) {
  for (uint8_t i = 0; i < DRUM_KIT_COUNT; ++i) {
    if (DRUM_KITS[i] == prog) return i;
  }
  return 0;
}

inline uint8_t sanitizeDrumKit(uint8_t prog) {
  for (uint8_t i = 0; i < DRUM_KIT_COUNT; ++i) {
    if (DRUM_KITS[i] == prog) return prog;
  }
  return 0; // Standard Set
}

// 16-Pad Drum layout: indices 0..7 = Top Row (Pads 1-8), 8..15 = Bottom Row (Pads 9-16)
constexpr uint8_t DRUM_PAD_NOTES[16] = {
  48, 50, 51, 54, 56, 60, 64, 75, // Top: HiMidTom, HiTom, Ride, Tamb, Cowbell, HiBongo, LoConga, Claves
  36, 38, 39, 37, 42, 46, 45, 49  // Bot: Kick, Snare, Clap, Rimshot, ClHH, OpHH, LoTom, Crash
};

constexpr const char* DRUM_PAD_NAMES[16] = {
  "Hi-Mid Tom", "High Tom", "Ride Cymbal", "Tambourine",
  "Cowbell", "Hi Bongo", "Low Conga", "Claves",
  "Kick 1", "Snare 1", "Hand Clap", "Rimshot",
  "Closed HH", "Open HH", "Low Tom", "Crash Cymb"
};

} // namespace mc::gm
