#include <Arduino.h>
#include <Network.h>
#include <ArduinoJson.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <FastLED.h>
#include <Update.h>
#include <microcell/log.h>
#include <microcell/midi.h>
#include <microcell/net_shell.h>
#include <microcell/ota/health_esp.h>
#include <microcell/ota/receiver_esp.h>
#include <microcell/setup_sysex_esp.h>
#include <microcell/control_protocol.h>
#include <microcell/controls.h>
#include <microcell/storage.h>
#include <microcell/uart_midi.h>
#include <microcell/usb_device_midi.h>

#include "board_chromafield.h"
#include "controls.h"
#include "engine.h"
#include "web_ui.h"

// ============================================================================
// LOCK-FREE COMMAND QUEUE (Core 0 Web/WS/Params -> Core 1 RenderTask)
// Zero mutex contention on the 60 FPS LED simulation loop.
// ============================================================================
enum CmdType : uint8_t {
  CMD_MORPH = 1, CMD_ATTR, CMD_PARAM, CMD_ORBIT,
  CMD_SCENE, CMD_SAVE_SCENE, CMD_TOGGLE_AUTO, CMD_TOGGLE_ARP, CMD_TOGGLE_BEAT, CMD_TOGGLE_TEST,
  CMD_CLEAR, CMD_NOTE, CMD_PERC, CMD_CC_LEARN, CMD_MIDI_RAW, CMD_CFG_PATCH,
  CMD_SET_AUTO, CMD_SET_ARP, CMD_SET_BEAT, CMD_SET_TEST, CMD_CONTROL
};

struct UiCommand {
  CmdType type;
  uint8_t a, b, c;
  float x, y;
};

struct CfgPatch {
  uint16_t mask;
  uint8_t bri, orig, ord, oct, lo, hi, psrc, pat, bpm;
  bool vert, serp;
  float gam;
};

// ============================================================================
// Declarative microcell-style Wiring Manifest for ChromaField
// ============================================================================

// 1. Board Topology & Core Transports
static mc::Storage       appStore(board::chromafield::NVS_APP_NS);
static mc::Storage       wifiStore(board::chromafield::NVS_WIFI_NS);
static mc::UartMidiIn    midiUart;
static mc::UsbDeviceMidi midiUsb;

// 2. Core-0 Network Shell (Wi-Fi/mDNS/OTA/UDP Log). Controls are declared in controls.h.
static mc::NetShell      net(wifiStore, nullptr, board::chromafield::NET_CONFIG);
static mc::NetShellSetup setupPort(net);
static mc::SetupSysEx setupSysEx(setupPort);

// 3. LED Simulation Engine (Core 1, 60 FPS, zero per-frame heap allocation)
static CRGB leds[NUM_LEDS];
static ChromaFieldEngine engine;

// 4. App-Level Async WebSocket Server (Port 80, Core 0 — 12 FPS binary RGB mirror)
static AsyncWebServer server(80);
static AsyncWebSocket ws("/ws");

static QueueHandle_t cmdQueue = nullptr;
static portMUX_TYPE mirrorMux = portMUX_INITIALIZER_UNLOCKED;
static portMUX_TYPE cfgMux    = portMUX_INITIALIZER_UNLOCKED;

static CfgPatch pendingCfgPatch = {};
static volatile bool hasPendingCfgPatch    = false;
static volatile bool pendingFlashSave      = false;
static volatile bool pendingBroadcastState = false;
static volatile bool pendingReboot         = false;
static volatile bool mirrorEnabled         = true;
static volatile bool httpStarted           = false;

// Mirror double-buffer (copied in <15 us under short spinlock)
static uint8_t sharedPreview[NUM_LEDS * 3];
static uint8_t mirrorTxBuf[NUM_LEDS * 3];

// Live Profiler Telemetry
static volatile uint32_t profFps         = 0;
static volatile uint32_t profSimUs       = 0;
static volatile uint32_t profLedUs       = 0;
static volatile uint32_t profMaxUs       = 0;
static volatile uint32_t wsMirrorDrops   = 0;
static volatile uint32_t uartMidiRxCount = 0;
static volatile uint32_t usbMidiRxCount  = 0;
static volatile uint32_t webMidiRxCount  = 0;

// ============================================================================
// RUNTIME FASTLED PIN DISPATCH (Supports changing LED GPIO in Web UI)
// ============================================================================
template <uint8_t PIN>
static void addFastLedPin() {
  FastLED.addLeds<WS2812B, PIN, GRB>(leds, NUM_LEDS);
}

static bool initFastLedRuntimePin(uint8_t pin) {
  switch (pin) {
    case 1:  addFastLedPin<1>();  return true;
    case 2:  addFastLedPin<2>();  return true;
    case 3:  addFastLedPin<3>();  return true;
    case 4:  addFastLedPin<4>();  return true;
    case 5:  addFastLedPin<5>();  return true;
    case 6:  addFastLedPin<6>();  return true;
    case 7:  addFastLedPin<7>();  return true;
    case 8:  addFastLedPin<8>();  return true;
    case 9:  addFastLedPin<9>();  return true;
    case 10: addFastLedPin<10>(); return true;
#if !defined(CONFIG_IDF_TARGET_ESP32C3)
    case 11: addFastLedPin<11>(); return true;
    case 12: addFastLedPin<12>(); return true;
    case 13: addFastLedPin<13>(); return true;
    case 14: addFastLedPin<14>(); return true;
    case 15: addFastLedPin<15>(); return true;
    case 16: addFastLedPin<16>(); return true;
    case 17: addFastLedPin<17>(); return true;
    case 18: addFastLedPin<18>(); return true;
    case 21: addFastLedPin<21>(); return true;
    case 38: addFastLedPin<38>(); return true;
    case 39: addFastLedPin<39>(); return true;
    case 40: addFastLedPin<40>(); return true;
    case 41: addFastLedPin<41>(); return true;
    case 42: addFastLedPin<42>(); return true;
    case 47: addFastLedPin<47>(); return true;
    case 48: addFastLedPin<48>(); return true;
#endif
    default:
      addFastLedPin<LED_DATA_PIN>();
      return false;
  }
}

// The control protocol (defined with its host below), and the management channel read from NVS.
static uint8_t loadedMgmtChannel = 0;
extern mc::ControlProtocol protocol;

// ============================================================================
// NVS PERSISTENCE VIA mc::Storage (Always called on Core 0 outside RT path)
// ============================================================================
static void loadPersistedState() {
  appStore.readSession([](Preferences& prefs) {
    if (prefs.isKey("cfg") && prefs.getBytesLength("cfg") == sizeof(MatrixConfig)) {
      MatrixConfig loaded;
      prefs.getBytes("cfg", &loaded, sizeof(loaded));
      if (loaded.magic == CFG_MAGIC) engine.cfg = loaded;
    }
    if (prefs.isKey("scn") && prefs.getBytesLength("scn") == sizeof(engine.scenes)) {
      prefs.getBytes("scn", engine.scenes, sizeof(engine.scenes));
    }
    if (prefs.isKey("cc") && prefs.getBytesLength("cc") == sizeof(engine.ccMaps)) {
      prefs.getBytes("cc", engine.ccMaps, sizeof(engine.ccMaps));
    }
    if (prefs.isKey("fgP") && prefs.isKey("bgP")) {
      float fgP[FG_PARAM_COUNT], bgP[BG_PARAM_COUNT];
      if (prefs.getBytesLength("fgP") == sizeof(fgP) && prefs.getBytesLength("bgP") == sizeof(bgP)) {
        prefs.getBytes("fgP", fgP, sizeof(fgP));
        prefs.getBytes("bgP", bgP, sizeof(bgP));
        engine.fg.glideTo(prefs.getFloat("fgX", 0.42f), prefs.getFloat("fgY", 0.74f), fgP, true);
        engine.bg.glideTo(prefs.getFloat("bgX", 0.14f), prefs.getFloat("bgY", 0.14f), bgP, true);
        engine.activeScene = prefs.getInt("actScn", 0);
      }
    }
    engine.autoMode = prefs.getBool("auto", true);
    engine.pcAnyChannel = prefs.getBool("pcAny", true);
    loadedMgmtChannel = static_cast<uint8_t>(prefs.getUChar("mgmt", 0));
  });
  engine.rebuildXyLut();
}

static void savePersistedState() {
  engine.cfg.magic = CFG_MAGIC;
  appStore.writeSession([](Preferences& prefs) {
    prefs.putBytes("cfg", &engine.cfg, sizeof(engine.cfg));
    prefs.putBytes("scn", engine.scenes, sizeof(engine.scenes));
    prefs.putBytes("cc",  engine.ccMaps, sizeof(engine.ccMaps));
    prefs.putFloat("fgX", engine.fg.tmx); prefs.putFloat("fgY", engine.fg.tmy);
    prefs.putFloat("bgX", engine.bg.tmx); prefs.putFloat("bgY", engine.bg.tmy);
    prefs.putBytes("fgP", engine.fg.tp, sizeof(engine.fg.tp));
    prefs.putBytes("bgP", engine.bg.tp, sizeof(engine.bg.tp));
    prefs.putInt("actScn", engine.activeScene);
    prefs.putBool("auto", engine.autoMode);
    prefs.putBool("pcAny", engine.pcAnyChannel);
    prefs.putUChar("mgmt", protocol.managementChannel());
  });
  mc::logPrintf("Saved ChromaField state to NVS");
}

static inline void enqueueCmd(const UiCommand& c) {
  if (cmdQueue) xQueueSend(cmdQueue, &c, 0);
}

// ============================================================================
// CONTROLS: the table in controls.h, its host (values and programs) and the control protocol.
// set() and recall() run on the render core (MIDI is drained there); Core 0 paths (HTTP, WS)
// go through requestControl(), which queues. SysEx is answered on Core 0 and only reads.
// ============================================================================
static const mc::ControlTable controlTable(chroma::CHROMAFIELD);

// A new firmware proves itself before it is kept, else the previous one boots (ota/health.h).
MC_OTA_HEALTH();
// Updates over SysEx on the configuration port (ota/receiver.h), signed, checked, then confirmed.
MC_OTA_UPDATES("chromafield", 1);
static volatile uint32_t persistDirtyAtMs = 0;

class ChromaHost : public mc::ControlHost {
public:
  float get(uint16_t i) override {
    const uint16_t n = controlTable.at(i).nrpn;
    float v;
    if (engineGet(n, engine.fg, chroma::MELODY_MORPH, chroma::MELODY_PARAMS, FG_PARAM_COUNT, v)) return v;
    if (engineGet(n, engine.bg, chroma::RHYTHM_MORPH, chroma::RHYTHM_PARAMS, BG_PARAM_COUNT, v)) return v;
    const MatrixConfig& c = engine.cfg;
    switch (n) {
      case chroma::N_BRIGHTNESS:   return c.brightness;
      case chroma::N_GAMMA:        return c.baseGamma;
      case chroma::N_COLOR_ORDER:  return c.colorOrder;
      case chroma::N_ORIGIN:       return c.origin;
      case chroma::N_VERTICAL:     return c.verticalAxis ? 1 : 0;
      case chroma::N_SERPENTINE:   return c.serpentine ? 1 : 0;
      case chroma::N_AUTO:         return engine.autoMode ? 1 : 0;
      case chroma::N_DEMO_ARP:     return engine.demoArpOn ? 1 : 0;
      case chroma::N_BEAT:         return engine.percBeatOn ? 1 : 0;
      case chroma::N_TEST:         return engine.testPatternOn ? 1 : 0;
      case chroma::N_BPM:          return c.bpm;
      case chroma::N_BEAT_PATTERN: return c.beatPattern;
      case chroma::N_PERC_SOURCE:  return c.percSource;
      case chroma::N_BASE_OCTAVE:  return c.baseOctave;
      case chroma::N_KEY_LOW:      return c.keyLow;
      case chroma::N_KEY_HIGH:     return c.keyHigh;
      case chroma::N_MGMT_CHANNEL: return protocol.managementChannel();
      case chroma::N_PC_ANY:       return engine.pcAnyChannel ? 1 : 0;
      case chroma::N_LED_PIN:      return c.ledPin;
      case chroma::N_RX_PIN:       return c.midiRxPin;
      case chroma::N_TX_PIN:       return c.midiTxPin;
      default:                     return 0;
    }
  }

  void set(uint16_t i, float v) override {
    if (i >= controlTable.size()) return;
    const mc::Control& ctl = controlTable.at(i);
    v = mc::clampControl(ctl, v);
    const uint16_t n = ctl.nrpn;
    const bool on = v >= 0.5f;
    const uint8_t u8 = static_cast<uint8_t>(v);
    if (n >= chroma::MELODY_MORPH && n < chroma::RHYTHM_MORPH) {
      if (n < chroma::MELODY_MORPH + 2) engine.autoMode = false;
      engineSet(n, engine.fg, chroma::MELODY_MORPH, chroma::MELODY_PARAMS, FG_PARAM_COUNT, v);
    } else if (n >= chroma::RHYTHM_MORPH && n < 0x300) {
      engineSet(n, engine.bg, chroma::RHYTHM_MORPH, chroma::RHYTHM_PARAMS, BG_PARAM_COUNT, v);
    } else {
      MatrixConfig& c = engine.cfg;
      bool lut = false;
      switch (n) {
        case chroma::N_BRIGHTNESS:   c.brightness = u8; FastLED.setBrightness(u8); break;
        case chroma::N_GAMMA:        c.baseGamma = v; break;
        case chroma::N_COLOR_ORDER:  c.colorOrder = u8; break;
        case chroma::N_ORIGIN:       c.origin = u8; lut = true; break;
        case chroma::N_VERTICAL:     c.verticalAxis = on; lut = true; break;
        case chroma::N_SERPENTINE:   c.serpentine = on; lut = true; break;
        case chroma::N_AUTO:         engine.autoMode = on; break;
        case chroma::N_DEMO_ARP:     engine.demoArpOn = on; break;
        case chroma::N_BEAT:         engine.percBeatOn = on; break;
        case chroma::N_TEST:         engine.testPatternOn = on; break;
        case chroma::N_BPM:          c.bpm = u8; break;
        case chroma::N_BEAT_PATTERN: c.beatPattern = u8; break;
        case chroma::N_PERC_SOURCE:  c.percSource = u8; break;
        case chroma::N_BASE_OCTAVE:  c.baseOctave = u8; break;
        case chroma::N_KEY_LOW:      c.keyLow = u8; break;
        case chroma::N_KEY_HIGH:     c.keyHigh = u8; break;
        case chroma::N_CLEAR:        if (on) engine.clearField(); break;
        case chroma::N_MGMT_CHANNEL: protocol.setManagementChannel(u8); break;
        case chroma::N_PC_ANY:       engine.pcAnyChannel = on; break;
        default: return; // the hardware pins: only through the web UI's Save Pins & Reboot
      }
      if (lut) {
        engine.rebuildXyLut();
        memset(leds, 0, sizeof(leds));
      }
    }
    if (ctl.flags & mc::CTL_PERSIST) persistDirtyAtMs = millis() | 1;
    pendingBroadcastState = true;
  }

  bool recall(uint8_t bank, uint8_t slot) override {
    if (bank == 0 && slot < 6) {
      engine.autoMode = false;
      engine.recallScene(slot, false);
    } else if (bank == 1 && slot < 8) {
      engine.autoMode = false;
      engine.fg.glideToAttractor(slot);
      engine.activeScene = -1;
    } else if (bank == 2 && slot < 8) {
      engine.bg.glideToAttractor(slot);
      engine.activeScene = -1;
    } else {
      return false;
    }
    pendingBroadcastState = true;
    return true;
  }

  bool store(uint8_t bank, uint8_t slot) override {
    if (bank != 0 || slot >= 6) return false; // engine presets are factory, read-only
    UiCommand u = {};
    u.type = CMD_SAVE_SCENE;
    u.a = slot;
    enqueueCmd(u);
    return true;
  }

  uint8_t slotCount(uint8_t bank) override { return bank == 0 ? 6 : (bank <= 2 ? 8 : 0); }

  const char* slotName(uint8_t bank, uint8_t slot) override {
    static const char* const SNAPSHOTS[6] = {"Snapshot 1", "Snapshot 2", "Snapshot 3", "Snapshot 4", "Snapshot 5", "Snapshot 6"};
    if (bank == 0 && slot < 6) return SNAPSHOTS[slot];
    if (bank == 1 && slot < 8) return chroma::MELODY_PRESETS[slot];
    if (bank == 2 && slot < 8) return chroma::RHYTHM_PRESETS[slot];
    return "";
  }

  bool slotValue(uint8_t bank, uint8_t slot, uint16_t i, float& out) override {
    const uint16_t n = controlTable.at(i).nrpn;
    if (bank == 0 && slot < 6) {
      const DualSnapshot& s = engine.scenes[slot];
      return pick(n, chroma::MELODY_MORPH, chroma::MELODY_PARAMS, FG_PARAM_COUNT, s.fgX, s.fgY, s.fgP, out) ||
             pick(n, chroma::RHYTHM_MORPH, chroma::RHYTHM_PARAMS, BG_PARAM_COUNT, s.bgX, s.bgY, s.bgP, out);
    }
    if (bank == 1 && slot < 8) {
      const auto& a = FG_ATTRACTORS[slot];
      return pick(n, chroma::MELODY_MORPH, chroma::MELODY_PARAMS, FG_PARAM_COUNT, a.x, a.y, a.p, out);
    }
    if (bank == 2 && slot < 8) {
      const auto& a = BG_ATTRACTORS[slot];
      return pick(n, chroma::RHYTHM_MORPH, chroma::RHYTHM_PARAMS, BG_PARAM_COUNT, a.x, a.y, a.p, out);
    }
    return false;
  }

  void versionBytes(uint8_t out[4]) override {
    // "major.minor.patch" -> four bytes, the last 0
    int v[3] = {0, 0, 0};
    sscanf(CHROMAFIELD_VERSION, "%d.%d.%d", &v[0], &v[1], &v[2]);
    for (int k = 0; k < 3; ++k) out[k] = static_cast<uint8_t>(v[k] & 0x7F);
    out[3] = 0;
  }

private:
  template <typename Space>
  static bool engineGet(uint16_t n, const Space& sp, uint16_t morph, uint16_t first, int count, float& out) {
    if (n == morph)     { out = sp.tmx; return true; }
    if (n == morph + 1) { out = sp.tmy; return true; }
    if (n == morph + 2) { out = sp.orbit ? 1 : 0; return true; }
    if (n >= first && n < first + count) { out = sp.tp[n - first]; return true; }
    return false;
  }

  template <typename Space>
  static void engineSet(uint16_t n, Space& sp, uint16_t morph, uint16_t first, int count, float v) {
    if (n == morph)          { sp.orbit = false; sp.setMorphXY(v, sp.tmy); engine.activeScene = -1; }
    else if (n == morph + 1) { sp.orbit = false; sp.setMorphXY(sp.tmx, v); engine.activeScene = -1; }
    else if (n == morph + 2) { sp.orbit = v >= 0.5f; }
    else if (n >= first && n < first + count) { sp.setParam(n - first, v, false); engine.activeScene = -1; }
  }

  static bool pick(uint16_t n, uint16_t morph, uint16_t first, int count, float x, float y, const float* p, float& out) {
    if (n == morph)     { out = x; return true; }
    if (n == morph + 1) { out = y; return true; }
    if (n >= first && n < first + count) { out = p[n - first]; return true; }
    return false;
  }
};

static ChromaHost chromaHost;
mc::ControlProtocol protocol(controlTable, chromaHost);

// Its frame for a preview over SysEx (FRAME?, 50), read where Core 1 draws it.
struct EngineFrames : mc::FrameSource {
  int width() const override { return engine.MW; }
  int height() const override { return engine.MH; }
  const uint8_t* rgb() const override { return engine.previewRgb; }
  uint32_t nowMs() const override { return millis(); }
};
static EngineFrames engineFrames;

// A control set from Core 0 (HTTP, WebSocket): by id, queued to the render core. Restart-only
// controls are refused here; the web UI's pin form keeps its own Save & Reboot path.
static bool requestControl(const char* id, float v) {
  int i = controlTable.indexOf(id);
  if (i < 0 || (controlTable.at(i).flags & mc::CTL_REBOOT)) return false;
  UiCommand u = {};
  u.type = CMD_CONTROL;
  u.a = static_cast<uint8_t>(i & 0xFF);
  u.b = static_cast<uint8_t>(i >> 8);
  u.x = v;
  enqueueCmd(u);
  return true;
}

// SysEx from the USB cables and DIN, assembled on the render core, answered on Core 0.
static constexpr uint8_t SRC_UART = 0x80;
struct SysExReq {
  uint8_t src;
  uint8_t len;
  uint8_t data[mc::SysExAssembler::CAP];
};
static QueueHandle_t sysexQueue = nullptr;

static void queueSysEx(void* ctx, const uint8_t* d, size_t n, uint8_t port) {
  if (!sysexQueue || n > sizeof(SysExReq::data)) return;
  SysExReq r;
  r.src = ctx ? port : SRC_UART;
  r.len = static_cast<uint8_t>(n);
  memcpy(r.data, d, n);
  xQueueSend(sysexQueue, &r, 0);
}

// Replies leave by the port the request came on: its USB cable, or the DIN out.
struct ReplyOut : mc::MidiOut {
  uint8_t src = 0;
  void writeRaw(const uint8_t* d, size_t n, bool mark = true) override {
    if (src == SRC_UART) {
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
// WEBSOCKET STATE JSON & NON-BLOCKING COMMAND HANDLER (Core 0)
// ============================================================================
static String buildStateJson() {
  JsonDocument doc;
  doc["type"]  = "state";
  doc["fgX"]   = engine.fg.tmx;
  doc["fgY"]   = engine.fg.tmy;
  doc["bgX"]   = engine.bg.tmx;
  doc["bgY"]   = engine.bg.tmy;
  doc["fgOrb"] = engine.fg.orbit;
  doc["bgOrb"] = engine.bg.orbit;
  doc["auto"]  = engine.autoMode;
  doc["arp"]   = engine.demoArpOn;
  doc["beat"]  = engine.percBeatOn;
  doc["test"]  = engine.testPatternOn;
  doc["scn"]   = engine.activeScene;
  doc["learn"] = engine.learningCcSlot;
  doc["mgmt"]  = protocol.managementChannel();
  doc["pcAny"] = engine.pcAnyChannel;

  JsonArray fp = doc["fgP"].to<JsonArray>();
  for (int i = 0; i < FG_PARAM_COUNT; i++) fp.add(engine.fg.tp[i]);
  JsonArray bp = doc["bgP"].to<JsonArray>();
  for (int i = 0; i < BG_PARAM_COUNT; i++) bp.add(engine.bg.tp[i]);
  JsonArray cc = doc["cc"].to<JsonArray>();
  for (int i = 0; i < 8; i++) cc.add(engine.ccMaps[i].cc);

  JsonObject c = doc["cfg"].to<JsonObject>();
  c["bri"]  = engine.cfg.brightness;
  c["orig"] = engine.cfg.origin;
  c["vert"] = engine.cfg.verticalAxis;
  c["serp"] = engine.cfg.serpentine;
  c["ord"]  = engine.cfg.colorOrder;
  c["gam"]  = engine.cfg.baseGamma;
  c["oct"]  = engine.cfg.baseOctave;
  c["lo"]   = engine.cfg.keyLow;
  c["hi"]   = engine.cfg.keyHigh;
  c["psrc"] = engine.cfg.percSource;
  c["pat"]  = engine.cfg.beatPattern;
  c["bpm"]  = engine.cfg.bpm;
  c["pLed"] = engine.cfg.ledPin;
  c["pRx"]  = engine.cfg.midiRxPin;
  c["pTx"]  = engine.cfg.midiTxPin;
  c["w"]    = MW;
  c["h"]    = MH;

  String out;
  serializeJson(doc, out);
  return out;
}

static void handleWsText(AsyncWebSocketClient* client, uint8_t* data, size_t len) {
  JsonDocument doc;
  if (deserializeJson(doc, data, len)) return;
  const char* cmd = doc["cmd"] | "";

  if (strcmp(cmd, "getState") == 0) {
    if (client->canSend()) client->text(buildStateJson());
    return;
  }
  if (strcmp(cmd, "mirror") == 0) {
    mirrorEnabled = doc["on"] | true;
    return;
  }
  if (strcmp(cmd, "saveFlash") == 0) {
    pendingFlashSave = true;
    return;
  }
  if (strcmp(cmd, "wifi") == 0) {
    const char* ssid = doc["ssid"] | "";
    const char* pass = doc["pass"] | "";
    if (strlen(ssid) > 0) {
      net.saveWifiCredentials(ssid, pass);
    }
    return;
  }
  if (strcmp(cmd, "pins") == 0) {
    uint8_t pLed = doc["led"] | engine.cfg.ledPin;
    uint8_t pRx  = doc["rx"]  | engine.cfg.midiRxPin;
    uint8_t pTx  = doc["tx"]  | engine.cfg.midiTxPin;
    engine.cfg.ledPin = pLed;
    engine.cfg.midiRxPin = pRx;
    engine.cfg.midiTxPin = pTx;
    pendingFlashSave = true;
    pendingReboot = true;
    return;
  }

  UiCommand u = {};
  if (strcmp(cmd, "morph") == 0) {
    u.type = CMD_MORPH; u.a = (strcmp(doc["sp"] | "fg", "bg") == 0) ? 1 : 0;
    u.x = doc["x"] | 0.5f; u.y = doc["y"] | 0.5f;
    enqueueCmd(u);
  } else if (strcmp(cmd, "attr") == 0) {
    u.type = CMD_ATTR; u.a = (strcmp(doc["sp"] | "fg", "bg") == 0) ? 1 : 0;
    u.b = doc["idx"] | 0;
    enqueueCmd(u);
  } else if (strcmp(cmd, "param") == 0) {
    u.type = CMD_PARAM; u.a = (strcmp(doc["sp"] | "fg", "bg") == 0) ? 1 : 0;
    u.b = doc["idx"] | 0; u.x = doc["v"] | 0.0f;
    enqueueCmd(u);
  } else if (strcmp(cmd, "orbit") == 0) {
    u.type = CMD_ORBIT; u.a = (strcmp(doc["sp"] | "fg", "bg") == 0) ? 1 : 0;
    enqueueCmd(u);
  } else if (strcmp(cmd, "scene") == 0) {
    u.type = CMD_SCENE; u.a = doc["idx"] | 0;
    enqueueCmd(u);
  } else if (strcmp(cmd, "saveScene") == 0) {
    u.type = CMD_SAVE_SCENE; u.a = doc["idx"] | 0;
    enqueueCmd(u);
  } else if (strcmp(cmd, "toggleAuto") == 0) {
    u.type = CMD_TOGGLE_AUTO; enqueueCmd(u);
  } else if (strcmp(cmd, "toggleArp") == 0) {
    u.type = CMD_TOGGLE_ARP; enqueueCmd(u);
  } else if (strcmp(cmd, "toggleBeat") == 0) {
    u.type = CMD_TOGGLE_BEAT; enqueueCmd(u);
  } else if (strcmp(cmd, "toggleTest") == 0) {
    u.type = CMD_TOGGLE_TEST; enqueueCmd(u);
  } else if (strcmp(cmd, "clear") == 0) {
    u.type = CMD_CLEAR; enqueueCmd(u);
  } else if (strcmp(cmd, "note") == 0) {
    u.type = CMD_NOTE; u.a = doc["n"] | 60; u.b = doc["v"] | 0;
    enqueueCmd(u);
  } else if (strcmp(cmd, "perc") == 0) {
    u.type = CMD_PERC; u.a = doc["k"] | 0;
    enqueueCmd(u);
  } else if (strcmp(cmd, "control") == 0) {
    requestControl(doc["id"] | "", doc["v"] | 0.0f);
  } else if (strcmp(cmd, "ccLearn") == 0) {
    u.type = CMD_CC_LEARN; u.a = static_cast<uint8_t>(static_cast<int8_t>(doc["slot"] | -1));
    enqueueCmd(u);
  } else if (strcmp(cmd, "cfg") == 0) {
    portENTER_CRITICAL(&cfgMux);
    if (doc["bri"].is<int>())   { pendingCfgPatch.bri  = doc["bri"];  pendingCfgPatch.mask |= (1 << 0); }
    if (doc["orig"].is<int>())  { pendingCfgPatch.orig = doc["orig"]; pendingCfgPatch.mask |= (1 << 1); }
    if (doc["vert"].is<bool>()) { pendingCfgPatch.vert = doc["vert"]; pendingCfgPatch.mask |= (1 << 2); }
    if (doc["serp"].is<bool>()) { pendingCfgPatch.serp = doc["serp"]; pendingCfgPatch.mask |= (1 << 3); }
    if (doc["ord"].is<int>())   { pendingCfgPatch.ord  = doc["ord"];  pendingCfgPatch.mask |= (1 << 4); }
    if (doc["gam"].is<float>()) { pendingCfgPatch.gam  = doc["gam"];  pendingCfgPatch.mask |= (1 << 5); }
    if (doc["oct"].is<int>())   { pendingCfgPatch.oct  = doc["oct"];  pendingCfgPatch.mask |= (1 << 6); }
    if (doc["lo"].is<int>())    { pendingCfgPatch.lo   = doc["lo"];   pendingCfgPatch.mask |= (1 << 7); }
    if (doc["hi"].is<int>())    { pendingCfgPatch.hi   = doc["hi"];   pendingCfgPatch.mask |= (1 << 8); }
    if (doc["psrc"].is<int>())  { pendingCfgPatch.psrc = doc["psrc"]; pendingCfgPatch.mask |= (1 << 9); }
    if (doc["pat"].is<int>())   { pendingCfgPatch.pat  = doc["pat"];  pendingCfgPatch.mask |= (1 << 10); }
    if (doc["bpm"].is<int>())   { pendingCfgPatch.bpm  = doc["bpm"];  pendingCfgPatch.mask |= (1 << 11); }
    hasPendingCfgPatch = true;
    portEXIT_CRITICAL(&cfgMux);
  }
}

static void onWsEvent(AsyncWebSocket*, AsyncWebSocketClient* client,
                      AwsEventType type, void* arg, uint8_t* data, size_t len) {
  if (type != WS_EVT_DATA) return;
  auto* info = static_cast<AwsFrameInfo*>(arg);
  if (!(info->final && info->index == 0 && info->len == len)) return;

  if (info->opcode == WS_BINARY && len == 4 && data[0] == 0xFE) {
    UiCommand u = {};
    u.type = CMD_MIDI_RAW;
    u.a = data[1]; u.b = data[2]; u.c = data[3];
    enqueueCmd(u);
  } else if (info->opcode == WS_TEXT) {
    handleWsText(client, data, len);
  }
}

static String reqParamStr(AsyncWebServerRequest* req, const char* name) {
  if (req->hasParam(name, true)) return req->getParam(name, true)->value();
  if (req->hasParam(name))       return req->getParam(name)->value();
  return "";
}

static void setupAsyncWebServer() {
  ws.onEvent(onWsEvent);
  server.addHandler(&ws);

  server.on("/", HTTP_GET, [](AsyncWebServerRequest* req) {
    req->send(200, "text/html", INDEX_HTML);
  });

  // The manifest (every control, engine and program bank) and the values, from controls.h
  server.on("/api/manifest", HTTP_GET, [](AsyncWebServerRequest* req) {
    String j;
    j.reserve(controlTable.manifestLength() + 16);
    controlTable.appendManifest(j);
    req->send(200, "application/json", j);
  });

  server.on("/api/params", HTTP_GET, [](AsyncWebServerRequest* req) {
    String j;
    j.reserve(2048);
    j += "{";
    for (uint16_t i = 0; i < controlTable.size(); ++i) {
      if (i) j += ',';
      j += '"'; j += controlTable.at(i).id; j += "\":";
      j += String(chromaHost.get(i), 4);
    }
    j += "}";
    req->send(200, "application/json", j);
  });

  server.on("/api/params", HTTP_POST, [](AsyncWebServerRequest* req) {
    String id = reqParamStr(req, "id");
    if (requestControl(id.c_str(), reqParamStr(req, "val").toFloat())) {
      req->send(200, "text/plain", "OK");
    } else {
      req->send(404, "text/plain", "Unknown or restart-only control");
    }
  });

  server.on("/api/logs", HTTP_GET, [](AsyncWebServerRequest* req) {
    String out;
    mc::log.dumpTo(out);
    req->send(200, "text/plain", out);
  });

  server.on("/api/logs/clear", HTTP_POST, [](AsyncWebServerRequest* req) {
    mc::log.clear();
    req->send(200, "text/plain", "OK");
  });

#if !defined(MC_OTA_WIFI) || MC_OTA_WIFI
  // HTTP firmware upload (same contract as the companion / mc::NetHttpSync: multipart field
  // "update" -> POST /update). Used by the Web UI and `pio run -e ota -t upload` (curl).
  server.on("/update", HTTP_POST,
    [](AsyncWebServerRequest* req) {
      bool ok = !Update.hasError();
      AsyncWebServerResponse* res = req->beginResponse(ok ? 200 : 500, "text/plain", ok ? "OK" : Update.errorString());
      res->addHeader("Connection", "close");
      req->send(res);
      if (ok) {
        net.setOtaProgress(true, 100);
        mc::logPrintf("Web OTA success, rebooting");
        net.requestReboot(800);
      } else {
        net.setOtaProgress(false, 0);
        mc::logPrintf("Web OTA error: %s", Update.errorString());
      }
    },
    [](AsyncWebServerRequest* req, const String& filename, size_t index, uint8_t* data, size_t len, bool final) {
      if (index == 0) {
        // A previous upload that died mid-way leaves the updater open; clear it so this one can begin.
        if (Update.isRunning()) Update.abort();
        req->onDisconnect([]() {
          if (Update.isRunning()) {
            Update.abort();
            net.setOtaProgress(false, 0);
            mc::logPrintf("Web OTA aborted (client disconnected)");
          }
        });
        net.setOtaProgress(true, 0);
        mc::logPrintf("Web OTA start: %s", filename.c_str());
        if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
          mc::logPrintf("Update.begin failed: %s", Update.errorString());
        }
      }
      if (len && Update.isRunning() && Update.write(data, len) != len) {
        mc::logPrintf("Update.write failed: %s", Update.errorString());
      }
      size_t total = req->contentLength();
      if (total > 0) {
        uint8_t pct = static_cast<uint8_t>(min<size_t>(99, ((index + len) * 100ULL) / total));
        if (pct != net.otaProgress()) net.setOtaProgress(true, pct);
      }
      if (final && Update.isRunning() && !Update.end(true)) {
        mc::logPrintf("Update.end failed: %s", Update.errorString());
      }
    });
#else
  server.on("/update", HTTP_POST, [](AsyncWebServerRequest* req) {
    req->send(403, "text/plain", "updates over Wi-Fi are off in this build (MC_OTA_WIFI=0): update over USB with cell-universe or a full flash");
  });
#endif

  server.begin();
  httpStarted = true;
}

// ============================================================================
// REAL-TIME RENDER + TRIPLE MIDI TASK (Pinned to Core 1 — Zero Mutex Blocking)
// ============================================================================
static void drainCommandsOnRenderCore() {
  if (hasPendingCfgPatch) {
    CfgPatch cp;
    portENTER_CRITICAL(&cfgMux);
    cp = pendingCfgPatch;
    pendingCfgPatch.mask = 0;
    hasPendingCfgPatch = false;
    portEXIT_CRITICAL(&cfgMux);

    bool needLut = false;
    if (cp.mask & (1 << 0))  { engine.cfg.brightness = cp.bri; FastLED.setBrightness(cp.bri); }
    if (cp.mask & (1 << 1))  { engine.cfg.origin = cp.orig; needLut = true; }
    if (cp.mask & (1 << 2))  { engine.cfg.verticalAxis = cp.vert; needLut = true; }
    if (cp.mask & (1 << 3))  { engine.cfg.serpentine = cp.serp; needLut = true; }
    if (cp.mask & (1 << 4))  { engine.cfg.colorOrder = cp.ord; }
    if (cp.mask & (1 << 5))  { engine.cfg.baseGamma = cp.gam; }
    if (cp.mask & (1 << 6))  { engine.cfg.baseOctave = cp.oct; }
    if (cp.mask & (1 << 7))  { engine.cfg.keyLow = cp.lo; }
    if (cp.mask & (1 << 8))  { engine.cfg.keyHigh = cp.hi; }
    if (cp.mask & (1 << 9))  { engine.cfg.percSource = cp.psrc; }
    if (cp.mask & (1 << 10)) { engine.cfg.beatPattern = cp.pat; }
    if (cp.mask & (1 << 11)) { engine.cfg.bpm = cp.bpm; }
    if (needLut) {
      engine.rebuildXyLut();
      memset(leds, 0, sizeof(leds));
      pendingBroadcastState = true;
    }
  }

  UiCommand u;
  while (xQueueReceive(cmdQueue, &u, 0) == pdTRUE) {
    switch (u.type) {
      case CMD_MORPH:
        if (u.a) { engine.bg.orbit = false; engine.bg.setMorphXY(u.x, u.y); }
        else     { if (engine.autoMode) { engine.autoMode = false; pendingBroadcastState = true; } engine.fg.orbit = false; engine.fg.setMorphXY(u.x, u.y); }
        engine.activeScene = -1;
        break;
      case CMD_ATTR:
        if (u.a) engine.bg.glideToAttractor(u.b);
        else     { engine.autoMode = false; engine.fg.glideToAttractor(u.b); }
        engine.activeScene = -1;
        pendingBroadcastState = true;
        break;
      case CMD_PARAM:
        if (u.a) engine.bg.setParam(u.b, u.x, true);
        else     engine.fg.setParam(u.b, u.x, true);
        engine.activeScene = -1;
        break;
      case CMD_ORBIT:
        if (u.a) engine.bg.orbit = !engine.bg.orbit;
        else     engine.fg.orbit = !engine.fg.orbit;
        pendingBroadcastState = true;
        break;
      case CMD_TOGGLE_AUTO: engine.autoMode = !engine.autoMode; pendingBroadcastState = true; break;
      case CMD_SET_AUTO:    engine.autoMode = (u.a != 0);       pendingBroadcastState = true; break;
      case CMD_SCENE:
        engine.autoMode = false;
        engine.recallScene(u.a, false);
        pendingBroadcastState = true;
        break;
      case CMD_SAVE_SCENE:
        engine.saveScene(u.a);
        pendingFlashSave = true;
        pendingBroadcastState = true;
        break;
      case CMD_TOGGLE_ARP:  engine.demoArpOn = !engine.demoArpOn;       pendingBroadcastState = true; break;
      case CMD_SET_ARP:     engine.demoArpOn = (u.a != 0);              pendingBroadcastState = true; break;
      case CMD_TOGGLE_BEAT: engine.percBeatOn = !engine.percBeatOn;     pendingBroadcastState = true; break;
      case CMD_SET_BEAT:    engine.percBeatOn = (u.a != 0);             pendingBroadcastState = true; break;
      case CMD_TOGGLE_TEST: engine.testPatternOn = !engine.testPatternOn; pendingBroadcastState = true; break;
      case CMD_SET_TEST:    engine.testPatternOn = (u.a != 0);          pendingBroadcastState = true; break;
      case CMD_CLEAR:       engine.clearField(); break;
      case CMD_NOTE:
        if (u.b > 0) engine.noteOn(u.a, u.b, 1);
        else         engine.noteOff(u.a);
        break;
      case CMD_PERC:        engine.triggerPercussion(u.a, 1.0f); break;
      case CMD_CC_LEARN:    engine.learningCcSlot = static_cast<int8_t>(u.a); pendingBroadcastState = true; break;
      case CMD_MIDI_RAW: {
        mc::MidiMsg msg = {0, u.a, u.b, u.c};
        webMidiRxCount++;
        if (!protocol.handle(msg)) engine.handleMidi(msg);
        break;
      }
      case CMD_CONTROL:
        chromaHost.set(static_cast<uint16_t>(u.a | (u.b << 8)), u.x);
        break;
      default: break;
    }
  }
}

static void renderTask(void*) {
  uint32_t lastMicros = micros();
  uint32_t fpsCount = 0, lastFpsMs = millis();
  uint64_t simAccumUs = 0, ledAccumUs = 0;
  uint32_t maxFrameUs = 0;
  constexpr uint32_t TARGET_FRAME_US = 16667; // 60 FPS target

  for (;;) {
    uint32_t nowUs = micros();
    uint32_t elapsedUs = nowUs - lastMicros;
    if (elapsedUs < TARGET_FRAME_US) {
      uint32_t waitMs = (TARGET_FRAME_US - elapsedUs) / 1000;
      if (waitMs > 0) vTaskDelay(pdMS_TO_TICKS(waitMs));
      else taskYIELD();
      nowUs = micros();
      elapsedUs = nowUs - lastMicros;
    }
    lastMicros = nowUs;
    float dt = clampf(static_cast<float>(elapsedUs) * 1e-6f, 0.005f, 0.05f);

    uint32_t t0 = micros();
    int prevLearn = engine.learningCcSlot;

    drainCommandsOnRenderCore();

    midiUart.drain([](const mc::MidiMsg& m) {
      if (m.isRealtime()) return;
      uartMidiRxCount++;
      if (!protocol.handle(m)) engine.handleMidi(m);
    });

    midiUsb.drain([](const mc::MidiMsg& m) {
      if (m.isRealtime()) return;
      usbMidiRxCount++;
      if (!protocol.handle(m)) engine.handleMidi(m);
    });

    if (net.isOtaActive()) engine.renderProgress(leds, net.otaProgress());
    else                   engine.step(dt, leds);
    uint32_t t1 = micros();

    if (prevLearn >= 0 && engine.learningCcSlot < 0) pendingBroadcastState = true;

    // Fast ~15 us double-buffer copy for Web UI mirror
    if (mirrorEnabled) {
      portENTER_CRITICAL(&mirrorMux);
      memcpy(sharedPreview, engine.previewRgb, sizeof(sharedPreview));
      portEXIT_CRITICAL(&mirrorMux);
    }

    FastLED.show();
    uint32_t t2 = micros();

    uint32_t simUs = t1 - t0;
    uint32_t ledUs = t2 - t1;
    uint32_t totUs = t2 - t0;
    simAccumUs += simUs;
    ledAccumUs += ledUs;
    if (totUs > maxFrameUs) maxFrameUs = totUs;
    fpsCount++;

    uint32_t nowMs = millis();
    if (nowMs - lastFpsMs >= 1000) {
      profFps   = fpsCount;
      profSimUs = fpsCount ? static_cast<uint32_t>(simAccumUs / fpsCount) : 0;
      profLedUs = fpsCount ? static_cast<uint32_t>(ledAccumUs / fpsCount) : 0;
      profMaxUs = maxFrameUs;
      fpsCount = 0; simAccumUs = 0; ledAccumUs = 0; maxFrameUs = 0;
      lastFpsMs = nowMs;
    }
  }
}

// ============================================================================
// SETUP & HOUSEKEEPING LOOP (Core 0: Mirror, NVS Save, Telemetry)
// ============================================================================
void setup() {
  health.begin();
  delay(150);
  cmdQueue = xQueueCreate(48, sizeof(UiCommand));

  sysexQueue = xQueueCreate(8, sizeof(SysExReq));
  // cable 0 the main port, cable 1 the configuration port (every channel is control there)
  midiUsb.begin(board::chromafield::USB_PRODUCT_NAME, board::chromafield::USB_MANUFACTURER, 2,
                board::chromafield::USB_CABLE_NAMES);
  midiUsb.onSysEx(queueSysEx, reinterpret_cast<void*>(1));
  midiUart.onSysEx(queueSysEx, nullptr);

  engine.init();
  loadPersistedState();
  protocol.setConfigPort(board::chromafield::CONFIG_CABLE);
  protocol.setManagementChannel(loadedMgmtChannel);
  int bad = controlTable.firstProblem();
  if (bad >= 0) mc::logPrintf("controls.h: control %d (%s) is malformed", bad, controlTable.at(bad).id);
  if (bad < 0) health.pass(mc::ota::CHECK_CONTROLS);
  else health.fail(mc::ota::CHECK_CONTROLS);

  initFastLedRuntimePin(engine.cfg.ledPin);
  FastLED.setCorrection(TypicalLEDStrip);
  FastLED.setDither(DISABLE_DITHER);
  FastLED.setMaxPowerInVoltsAndMilliamps(board::chromafield::LED_MAX_VOLTS, board::chromafield::LED_MAX_MA);
  FastLED.setBrightness(engine.cfg.brightness);
  FastLED.clear(true);

  midiUart.begin(board::chromafield::makeMidiInConfig(engine.cfg.midiRxPin, engine.cfg.midiTxPin));

  // Start AsyncWebServer once NetShell brings STA or SoftAP up on Core 0
  net.setOnNetUp([](mc::NetShell&, void*) {
    if (!httpStarted) setupAsyncWebServer();
  }, nullptr);
  net.beginOff();
  net.start();

#if CONFIG_FREERTOS_UNICORE
  xTaskCreate(renderTask, "ChromaRender", 8192, nullptr, 2, nullptr);
#else
  xTaskCreatePinnedToCore(renderTask, "ChromaRender", 8192, nullptr, 3, nullptr, 1);
#endif

  mc::logPrintf("ChromaField %dx%d boot complete (LED:G%u RX:G%u USB:%s)", MW, MH,
                engine.cfg.ledPin, engine.cfg.midiRxPin,
                midiUsb.isSupported() ? "ON" : "OFF");
  updates.setVersion(CHROMAFIELD_VERSION);
  protocol.setExtension(&updates);
  protocol.addExtension(&setupSysEx);
  protocol.setFrames(&engineFrames);
  health.pass(mc::ota::CHECK_SETUP);
}

static uint32_t lastMirrorMs = 0;
static uint32_t lastStatMs   = 0;

void loop() {
  health.step();
  mc::ota::serviceUpdates(updates, health);
  if (httpStarted) ws.cleanupClients(4);
  uint32_t now = millis();

  // SysEx requests of the control protocol, answered from Core 0 by the port they came on
  SysExReq rq;
  while (sysexQueue && xQueueReceive(sysexQueue, &rq, 0) == pdTRUE) {
    replyOut.src = rq.src;
    protocol.handleSysEx(rq.data, rq.len, replyOut, rq.src);
  }
  // a device setting changed by the protocol is kept 2 s after the last change
  if (persistDirtyAtMs && now - persistDirtyAtMs > 2000) {
    persistDirtyAtMs = 0;
    pendingFlashSave = true;
  }

  if (pendingFlashSave) {
    pendingFlashSave = false;
    savePersistedState();
  }
  if (pendingReboot) {
    delay(250);
    ESP.restart();
  }
  if (httpStarted && pendingBroadcastState && ws.count() > 0) {
    pendingBroadcastState = false;
    if (ws.availableForWriteAll()) ws.textAll(buildStateJson());
  }

  // Non-blocking 12 FPS binary RGB mirror with backpressure check
  if (httpStarted && ws.count() > 0 && mirrorEnabled && (now - lastMirrorMs >= 83)) {
    lastMirrorMs = now;
    if (ws.availableForWriteAll()) {
      portENTER_CRITICAL(&mirrorMux);
      memcpy(mirrorTxBuf, sharedPreview, sizeof(mirrorTxBuf));
      portEXIT_CRITICAL(&mirrorMux);
      ws.binaryAll(mirrorTxBuf, sizeof(mirrorTxBuf));
    } else {
      wsMirrorDrops++;
    }
  }

  if (httpStarted && ws.count() > 0 && (now - lastStatMs >= 333)) {
    lastStatMs = now;
    if (ws.availableForWriteAll()) {
      JsonDocument doc;
      doc["type"]   = "stat";
      doc["fps"]    = profFps;
      doc["simUs"]  = profSimUs;
      doc["ledUs"]  = profLedUs;
      doc["maxUs"]  = profMaxUs;
      doc["heap"]   = ESP.getFreeHeap() / 1024;
      doc["drop"]   = wsMirrorDrops;
      doc["uart"]   = uartMidiRxCount;
      doc["usb"]    = usbMidiRxCount;
      doc["web"]    = webMidiRxCount;
      doc["usbEn"]  = midiUsb.isSupported();
      doc["ledPin"] = engine.cfg.ledPin;
      doc["ip"]     = net.currentIp();
      doc["fgX"]    = engine.fg.mx;
      doc["fgY"]    = engine.fg.my;
      JsonArray chs = doc["chs"].to<JsonArray>();
      for (int c = 0; c < 16; c++) {
        if (engine.ch[c].energy > 0.05f || engine.ch[c].heldCount > 0) {
          JsonObject o = chs.add<JsonObject>();
          o["ch"] = c + 1;
          o["r"]  = roleName(engine.ch[c].role);
          o["x"]  = engine.ch[c].x;
          o["y"]  = engine.ch[c].y;
          o["g"]  = ((int)(engine.ch[c].avgGate * 100)) / 100.0f;
          o["p"]  = ((int)(engine.ch[c].avgPoly * 10)) / 10.0f;
        }
      }
      String s;
      serializeJson(doc, s);
      ws.textAll(s);
    }
  }

  delay(10);
}
