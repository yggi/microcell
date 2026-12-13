#pragma once
// ChromaField's build-time defaults: geometry and pins, each overridable with a -D build flag
// (platformio.ini) and the pins again at run time from NVS. Pure, so the controls (and the
// manifest the release tool writes from them) need no Arduino.
#ifndef MATRIX_W
#define MATRIX_W 20 // default geometry; override with -DMATRIX_W / -DMATRIX_H build flags
#endif
#ifndef MATRIX_H
#define MATRIX_H 20
#endif
#ifndef LED_DATA_PIN
#define LED_DATA_PIN 13
#endif
#ifndef MIDI_RX_PIN
#define MIDI_RX_PIN 11
#endif
#ifndef MIDI_TX_PIN
#define MIDI_TX_PIN 12
#endif
