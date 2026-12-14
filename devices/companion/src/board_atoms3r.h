#pragma once
#include <Arduino.h>
#include <microcell/uart_midi.h>

// Compile-time hardware topology for M5Stack AtomS3R + Unit MIDI SAM2695 + Dual TRS MIDI Outs.
// Keeping board pinouts/UART assignments here cleanly separates hardware topology from musical state.
namespace board::atoms3r {

constexpr const char* NVS_NAMESPACE = "keycomp";

// Reserved for future I2C peripherals (e.g. Wii Nunchuck expressive controller)
constexpr int RESERVED_I2C_SDA = 38;
constexpr int RESERVED_I2C_SCL = 39;

// Bus A: Internal SAM2695 ROMpler on Grove Port (UART2, TX=GPIO2, RX=GPIO1)
inline const mc::UartMidiConfig BUS_A_SAM = {
  &Serial2, 2, 1, 512, 31250, "BusA-SAM"
};

// Bus B: Zoom LiveTrak L6max isolated TRS Type-A MIDI Out (UART1, TX=GPIO5)
inline const mc::UartMidiConfig BUS_B_MIXER = {
  &Serial1, 5, -1, 256, 31250, "BusB-L6M"
};

// Bus C: External Synth/Groovebox TRS Type-A MIDI Out (UART0, TX=GPIO6; no Serial debug prints!)
inline const mc::UartMidiConfig BUS_C_EXT = {
  &Serial, 6, -1, 512, 31250, "BusC-EXT"
};

// The configuration port: Bus A's RX (GPIO1), the Unit MIDI's DIN in. In its Bypass mode the unit
// passes DIN in to the controller and on to DIN out; the controller's TX reaches only the SAM2695,
// so replies leave on Bus C (docs.m5stack.com/en/unit/Unit_MIDI, read, not run on hardware).
// Bus A's port opens Serial2 with this RX pin; the input only reads it.
constexpr uint8_t CONFIG_PORT = 1;
inline const mc::UartMidiInConfig CONFIG_IN = {
  &Serial2, 1, 2, 256, 31250, CONFIG_PORT, "Config-In"
};

} // namespace board::atoms3r
