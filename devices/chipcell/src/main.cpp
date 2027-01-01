// ChipCell: a four-voice retro chip synth on an ESP32-S3 or C3, played over MIDI, heard from one GPIO.
//
//   Core 1 (the S3; the C3's only core at a higher priority): the audio task. It reads MIDI from DIN
//   and USB, sets controls, renders the chip (microcell/chip/chip.h) in blocks of 64 samples and
//   hands them to I2S PDM by DMA, which paces it. Nothing else touches the chip.
//   Core 0: Wi-Fi, the web page and its API, SysEx replies of the control protocol, NVS.
//
// Everything a host can change is a control in controls.h.
#include <Arduino.h>
#include <WebServer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <microcell/chip/chip.h>
#include <microcell/chip/programs.h>
#include <microcell/control_protocol.h>
#include <microcell/controls.h>
#include <microcell/kept.h>
#include <microcell/log.h>
#include <microcell/net_control_api.h>
#include <microcell/net_http_sync.h>
#include <microcell/net_shell.h>
#include <microcell/ota/health_esp.h>
#include <microcell/ota/receiver_esp.h>
#include <microcell/out/audio_pdm.h>
#include <microcell/setup_sysex_esp.h>
#include <microcell/storage.h>
#include <microcell/sysex_inbox.h>
#include <microcell/uart_midi.h>
#include <microcell/usb_device_midi.h>

#include "controls.h"
#include "declared_board.h"
#include "web_ui.h"

using namespace chipcell;

static mc::Storage appStore(board::chipcell::NVS_APP_NS);
static mc::Storage wifiStore(board::chipcell::NVS_WIFI_NS);
static mc::UartMidiIn midiUart;
static mc::UsbDeviceMidi midiUsb;
static mc::NetShell net(wifiStore, nullptr, board::chipcell::NET_CONFIG);
static mc::NetShellSetup setupPort(net);
static mc::SetupSysEx setupSysEx(setupPort);
static mc::NetHttpSync http(80);
using AudioOut = mc::out::AudioPdm;
static AudioOut audio;
static Chip chip;

static const mc::ControlTable controlTable(CHIPCELL);

// A new firmware proves itself before it is kept, else the previous one boots (ota/health.h).
MC_OTA_HEALTH();
// Updates over SysEx on the configuration port (ota/receiver.h), signed, checked, then confirmed.
MC_OTA_UPDATES("chipcell", 2);

// ---- device settings the chip doesn't hold -------------------------------------------------------
static uint8_t melodyChannel = 1, rhythmChannel = 10;
static bool thru = true;
static float pins[4] = {AUDIO_A_PIN, AUDIO_B_PIN, MIDI_RX_PIN, MIDI_TX_PIN};

// ---- snapshots (bank 0) ----------------------------------------------------------------------------
static Programs<SNAPSHOTS> programs(chip);

// ---- what Core 0 asks of the audio task ------------------------------------------------------------
enum CmdType : uint8_t { CMD_SET = 1, CMD_PROGRAM, CMD_NOTE, CMD_HIT };
struct Cmd {
  CmdType type;
  uint8_t a, b;
  uint16_t index;
  float v;
};
static QueueHandle_t cmdQueue = nullptr;

static volatile uint32_t stateDirtyAtMs = 0; // something kept in NVS changed: saved 2 s after the last change
static volatile bool snapsDirty = false;
static volatile bool rebootRequested = false;

// ============================================================================
// The control host: a control's value, by its index in the table
// ============================================================================
class ChipHost : public mc::ControlHost {
public:
  float get(uint16_t i) override {
    const uint16_t n = controlTable.at(i).nrpn;
    float v;
    if (programs.get(n, v)) return v;
    switch (n) {
      case N_OUT_MODE:                return chip.outputMode();
      case N_OUT_VOLUME:              return chip.masterVolume();
      case N_CHIP_FRAME_CLOCK:        return chip.frameClock();
      case N_CHIP_CRUSH_BITS:         return chip.crushBitCount();
      case N_CHIP_CRUSH_HOLD:         return chip.crushHoldCount();
      case N_CHIP_MELODY_VOICES:      return chip.melodyVoiceCount();
      case N_CHIP_STEAL:              return chip.stealPolicy();
      case N_MIDI_MANAGEMENT_CHANNEL: return protocolMgmt();
      case N_MIDI_MELODY_CHANNEL:     return melodyChannel;
      case N_MIDI_RHYTHM_CHANNEL:     return rhythmChannel;
      case N_MIDI_THRU:               return thru ? 1 : 0;
      case N_HW_AUDIO_PIN_A:          return pins[0];
      case N_HW_AUDIO_PIN_B:          return pins[1];
      case N_HW_MIDI_RX_PIN:          return pins[2];
      case N_HW_MIDI_TX_PIN:          return pins[3];
      default:                        return 0;
    }
  }

  // On the audio task only (the protocol's NRPN, MIDI CCs, the web page's queued sets).
  void set(uint16_t i, float v) override {
    if (i >= controlTable.size()) return;
    const mc::Control& c = controlTable.at(i);
    v = mc::clampControl(c, v);
    const uint16_t n = c.nrpn;
    const uint8_t u8 = static_cast<uint8_t>(v);
    if (!programs.set(n, v)) switch (n) {
      case N_OUT_MODE:                chip.setOutput(u8); audio.setBridged(u8 == OUT_PIEZO_BRIDGED); break;
      case N_OUT_VOLUME:              chip.setVolume(v); break;
      case N_CHIP_FRAME_CLOCK:        chip.setFrameClock(u8); break;
      case N_CHIP_CRUSH_BITS:         chip.setCrush(u8, chip.crushHoldCount()); break;
      case N_CHIP_CRUSH_HOLD:         chip.setCrush(chip.crushBitCount(), u8); break;
      case N_CHIP_MELODY_VOICES:      chip.setMelodyVoices(u8); break;
      case N_CHIP_STEAL:              chip.setSteal(u8); break;
      case N_MIDI_MANAGEMENT_CHANNEL: setProtocolMgmt(u8); break;
      case N_MIDI_MELODY_CHANNEL:     chip.allNotesOff(); melodyChannel = u8; break;
      case N_MIDI_RHYTHM_CHANNEL:     rhythmChannel = u8; break;
      case N_MIDI_THRU:               thru = v >= 0.5f; break;
      case N_PLAY_PANIC:              if (v >= 0.5f) chip.allSoundOff(); break;
      case N_HW_AUDIO_PIN_A:          pins[0] = v; break; // restart-only: the web page's "Save pins & restart"
      case N_HW_AUDIO_PIN_B:          pins[1] = v; break;
      case N_HW_MIDI_RX_PIN:          pins[2] = v; break;
      case N_HW_MIDI_TX_PIN:          pins[3] = v; break;
      default:                        return;
    }
    if (c.flags & (mc::CTL_PERSIST | mc::CTL_PRESET)) stateDirtyAtMs = millis() | 1;
  }

  bool recall(uint8_t bank, uint8_t slot) override {
    if (!programs.recall(bank, slot)) return false;
    stateDirtyAtMs = millis() | 1;
    return true;
  }

  // Any core; saved on Core 0.
  bool store(uint8_t bank, uint8_t slot) override {
    if (!programs.store(bank, slot)) return false;
    snapsDirty = true;
    return true;
  }

  uint8_t slotCount(uint8_t bank) override { return programs.count(bank); }
  const char* slotName(uint8_t bank, uint8_t slot) override { return programs.name(bank, slot); }
  bool slotValue(uint8_t bank, uint8_t slot, uint16_t i, float& out) override {
    return programs.value(bank, slot, controlTable.at(i).nrpn, out);
  }

private:
  static uint8_t protocolMgmt();
  static void setProtocolMgmt(uint8_t ch);
};

static ChipHost host;
static mc::ControlProtocol protocol(controlTable, host);
uint8_t ChipHost::protocolMgmt() { return protocol.managementChannel(); }
void ChipHost::setProtocolMgmt(uint8_t ch) { protocol.setManagementChannel(ch); }

// ============================================================================
// NVS: every kept control's value in table order, under a hash of the table's ids; the snapshots
// ============================================================================
static mc::KeptValues<CONTROL_COUNT> kept;

static void saveState() {
  kept.take(controlTable, host);
  appStore.putBytes("state", &kept, sizeof(kept));
}

static void loadState() {
  if (!appStore.getBytes("state", &kept, sizeof(kept)) || !kept.give(controlTable, host)) {
    mc::setDefaults(controlTable, host);
    applyMelodyPreset(chip, 0);
    applyRhythmPreset(chip, 0);
  }
  if (!appStore.getBytes("snaps", programs.snaps, sizeof(programs.snaps))) memset(programs.snaps, 0, sizeof(programs.snaps));
  stateDirtyAtMs = 0;
}

// ============================================================================
// MIDI, on the audio task
// ============================================================================
static constexpr uint8_t SRC_DIN = 0x80;

struct DinOut : mc::MidiOut {
  // Whole messages a call, so a thru byte never lands inside a reply.
  void writeRaw(const uint8_t* d, size_t n, bool = true) override { Serial1.write(d, n); }
};
static DinOut dinOut;

static void handleMidi(const mc::MidiMsg& m, bool fromDin) {
  if (fromDin && thru) dinOut.send(m, false);
  if (m.isRealtime()) {
    if (m.status == 0xF8) chip.clockPulse();
    return;
  }
  mc::MidiMsg c = m;
  if (fromDin) c.port = 0xFE;            // DIN carries the management channel, never the config port
  if (protocol.handle(c)) return;
  const uint8_t ch = m.channel();
  const bool mel = ch == melodyChannel, rhy = ch == rhythmChannel && !mel;
  if (!mel && !rhy) return;
  if (m.isNoteOn()) { if (mel) chip.noteOn(m.data1, m.data2); else chip.hit(m.data1, m.data2); return; }
  if (m.isNoteOff()) { if (mel) chip.noteOff(m.data1); return; }
  if (m.isPitchBend()) { if (mel) chip.bend(static_cast<int16_t>(((m.data2 << 7) | m.data1) - 8192)); return; }
  if (m.isProgramChange()) { host.recall(mel ? 1 : 2, m.data1); return; }
  if (m.isCc()) {
    if (m.data1 == 120) { chip.allSoundOff(); return; }
    if (m.data1 == 123) { chip.allNotesOff(); return; }
    mc::performanceCc(controlTable, host, mel ? MELODY : RHYTHM, m.data1, m.data2);
  }
}

// SysEx is answered on Core 0: a manifest is many messages, and DIN sends 3 bytes a millisecond.
static mc::SysExInbox sysexInbox;

static void queueSysEx(void* ctx, const uint8_t* d, size_t n, uint8_t port) { sysexInbox.put(ctx ? port : SRC_DIN, d, n); }

struct ReplyOut : mc::MidiOut {
  uint8_t src = 0;
  void writeRaw(const uint8_t* d, size_t n, bool mark = true) override {
    if (src == SRC_DIN) {
      // never fill the UART's buffer, so the audio task's thru never waits on a reply
      while (Serial1.availableForWrite() < static_cast<int>(n) + 32) delay(1);
      Serial1.write(d, n);
    } else {
      midiUsb.setTxCable(src);
      midiUsb.writeRaw(d, n, mark);
      midiUsb.setTxCable(0);
    }
  }
};
static ReplyOut replyOut;

// ============================================================================
// The audio task
// ============================================================================
static volatile uint32_t renderUsAvg = 0, renderUsMax = 0;

static void audioTask(void*) {
  static int16_t buf[AudioOut::BLOCK];
  uint32_t acc = 0, n = 0, peak = 0;
  for (;;) {
    Cmd c;
    while (xQueueReceive(cmdQueue, &c, 0) == pdTRUE) {
      switch (c.type) {
        case CMD_SET:     host.set(c.index, c.v); break;
        case CMD_PROGRAM: host.recall(c.a, c.b); break;
        case CMD_NOTE:    if (c.b) chip.noteOn(c.a, c.b); else chip.noteOff(c.a); break;
        case CMD_HIT:     chip.hit(c.a, c.b); break;
      }
    }
    midiUart.drain([](const mc::MidiMsg& m) { handleMidi(m, true); });
    midiUsb.drain([](const mc::MidiMsg& m) { handleMidi(m, false); });

    const uint32_t t0 = micros();
    chip.render(buf, AudioOut::BLOCK);
    const uint32_t us = micros() - t0;
    acc += us; if (us > peak) peak = us;
    if (++n == 500) { renderUsAvg = acc / n; renderUsMax = peak; acc = n = peak = 0; }

    audio.write(buf, AudioOut::BLOCK);
  }
}

// ============================================================================
// The web page's API (Core 0)
// ============================================================================
static void enqueue(const Cmd& c) { if (cmdQueue) xQueueSend(cmdQueue, &c, pdMS_TO_TICKS(20)); }

struct WebAsk {
  void control(uint16_t i, float v) { enqueue({CMD_SET, 0, 0, i, v}); }
  void program(uint8_t bank, uint8_t slot) { enqueue({CMD_PROGRAM, bank, slot, 0, 0}); }
  void note(uint8_t n, uint8_t vel) { enqueue({CMD_NOTE, n, vel, 0, 0}); }
  void hit(uint8_t n, uint8_t vel) { enqueue({CMD_HIT, n, vel, 0, 0}); }
};
static WebAsk webAsk;

static void mountRoutes(WebServer& s, mc::NetShell&, void*) {
  mc::mountControlApi(s, controlTable, host, webAsk);
  // The restart-only controls: written straight to the saved state, then a restart.
  s.on("/api/pins", HTTP_POST, [&s]() {
    for (uint16_t i = 0; i < controlTable.size(); ++i) {
      const mc::Control& c = controlTable.at(i);
      if ((c.flags & mc::CTL_REBOOT) && s.hasArg(c.id)) host.set(i, s.arg(c.id).toFloat());
    }
    saveState();
    s.send(200, "text/plain", "Restarting");
    rebootRequested = true;
  });
  s.on("/api/stats", HTTP_GET, [&s]() {
    String j = "{\"renderUs\":" + String(renderUsAvg) + ",\"renderUsMax\":" + String(renderUsMax) +
               ",\"blockUs\":" + String(AudioOut::BLOCK * 1000000UL / SAMPLE_RATE) +
               ",\"heap\":" + String(ESP.getFreeHeap()) + ",\"audio\":" + (audio.running() ? "true" : "false") + "}";
    s.send(200, "application/json", j);
  });
}

// ============================================================================
// setup and Core 0's loop
// ============================================================================
void setup() {
  health.begin();
  delay(100);
  cmdQueue = xQueueCreate(32, sizeof(Cmd));
  sysexInbox.begin(8);

  const int bad = controlTable.firstProblem();
  if (bad >= 0) mc::logPrintf("controls.h: control %d (%s) is malformed", bad, controlTable.at(bad).id);
  if (bad < 0) health.pass(mc::ota::CHECK_CONTROLS);
  else health.fail(mc::ota::CHECK_CONTROLS);
  loadState();

  midiUsb.begin(board::chipcell::USB_PRODUCT_NAME, board::chipcell::USB_MANUFACTURER, 2, board::chipcell::USB_CABLE_NAMES);
  midiUsb.onSysEx(queueSysEx, reinterpret_cast<void*>(1));
  midiUart.onSysEx(queueSysEx, nullptr);
  Serial1.setTxBufferSize(512);
  midiUart.begin(Serial1, static_cast<int>(pins[2]), static_cast<int>(pins[3]), 512);
  protocol.setConfigPort(midiUsb.isSupported() ? board::chipcell::CONFIG_CABLE : 0xFF);

  const bool audioOk = audio.begin(SAMPLE_RATE, static_cast<int>(pins[0]), static_cast<int>(pins[1]));
  audio.setBridged(chip.outputMode() == OUT_PIEZO_BRIDGED);

  http.setCustomIndexHtml(WEB_UI_HTML);
  http.setRouteMounter(mountRoutes, nullptr);
  http.attachTo(net);
  net.beginOff();
  net.start();

#if CONFIG_FREERTOS_UNICORE
  xTaskCreate(audioTask, "ChipAudio", 6144, nullptr, 5, nullptr);
#else
  xTaskCreatePinnedToCore(audioTask, "ChipAudio", 6144, nullptr, 5, nullptr, 1);
#endif

  mc::logPrintf("ChipCell %s: audio %s on GPIO %d (B %d), MIDI RX %d TX %d, USB %s", CHIPCELL_VERSION,
                audioOk ? "PDM" : "FAILED", static_cast<int>(pins[0]), static_cast<int>(pins[1]),
                static_cast<int>(pins[2]), static_cast<int>(pins[3]), midiUsb.isSupported() ? "on" : "off");
  updates.setVersion(CHIPCELL_VERSION);
  protocol.setExtension(&updates);
  protocol.addExtension(&setupSysEx);
  health.pass(mc::ota::CHECK_SETUP);
}

void loop() {
  health.step();
  mc::ota::serviceUpdates(updates, health);
  mc::SysExInbox::Request rq;
  while (sysexInbox.take(rq)) {
    replyOut.src = rq.src;
    protocol.handleSysEx(rq.data, rq.len, replyOut, rq.src);
  }
  const uint32_t now = millis();
  if (stateDirtyAtMs && now - stateDirtyAtMs > 2000) {
    stateDirtyAtMs = 0;
    saveState();
  }
  if (snapsDirty) {
    snapsDirty = false;
    appStore.putBytes("snaps", programs.snaps, sizeof(programs.snaps));
  }
  if (rebootRequested) {
    delay(300);
    ESP.restart();
  }
  delay(5);
}
