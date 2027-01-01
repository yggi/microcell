// protocell: microcell's reference device for sound engines and cells, an ESP32-S3-Zero with a MAX98357A amplifier.
//
//   Core 1: the audio task alone (audio.h). Nothing else is ever placed there: a task that names no core gets core 0.
//   Core 0: the midi task (every millisecond, the only one that writes to the engines), the free pins' (sensing.h,
//   every four), then Arduino's loop: SysEx
//   replies, the console, the LED, the button, what is kept in NVS; the hardware test while it runs, and the loader
//   (loader.h) while it builds an instrument.
//
// Everything a host can change is a control in controls.h. There is no Wi-Fi.
#include <Arduino.h>
#include <algorithm>
#include <USB.h>
#include <USBCDC.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <microcell/control_protocol.h>
#include <microcell/controls.h>
#include <microcell/engine/port.h>
#include <microcell/in/button.h>
#include <microcell/log.h>
#include <microcell/ota/health_esp.h>
#include <microcell/ota/receiver_esp.h>
#include <microcell/out/ws2812.h>
#include <microcell/rt/console.h>
#include <microcell/rt/probe.h>
#include <microcell/rt/report.h>
#include <microcell/setup_about_esp.h>
#include <microcell/storage.h>
#include <microcell/usb_device_midi.h>

#include "audio.h"
#include "board.h"
#include "channels.h"
#include "clock.h"
#include "controls.h"
#include "hands.h"
#include "hardware_test.h"
#include "held.h"
#include "loader.h"
#include "plays.h"
#include "processors.h"
#include "recording.h"
#include "sensing.h"
#include "slots.h"
#include "songs.h"
#include "ways.h"

using namespace protocell;

SET_LOOP_TASK_STACK_SIZE(16 * 1024);  // the log is copied on it whole (6 KB); an instrument from a host is read on it (14 KB on a computer, whose pointers are twice as wide)
MC_RT_COUNT_ALLOCATIONS();

// The cells library's wave tables and delay lines (platformio.ini MC_CELLS_HOT_MALLOC), placed by the loader's `keep`
void* protocell_hot_malloc(size_t bytes) { return mc::rt::place::hot(bytes); }
void protocell_hot_free(void* p) { mc::rt::place::letGo(p); }

// A task made without a core (FreeRTOS's "either") runs on core 0. TinyUSB's is one, at the highest priority there is:
// on core 1 it would run before the audio task.
extern "C" BaseType_t __real_xTaskCreatePinnedToCore(TaskFunction_t, const char*, uint32_t, void*, UBaseType_t, TaskHandle_t*, BaseType_t);
extern "C" BaseType_t __wrap_xTaskCreatePinnedToCore(TaskFunction_t f, const char* name, uint32_t stack, void* arg, UBaseType_t priority,
                                                     TaskHandle_t* out, BaseType_t core) {
  return __real_xTaskCreatePinnedToCore(f, name, stack, arg, priority, out, core == tskNO_AFFINITY ? 0 : core);
}

static mc::Storage store("protocell");
static const mc::ControlTable controlTable(PROTOCELL);

static constexpr uint8_t CONFIG_CABLE = 1;
static const char* const CABLE_NAMES[] = {"protocell", "protocell Config"};
static mc::UsbDeviceMidi usbMidi;
static USBCDC usbSerial;

static mc::AboutSetup setupPort;
static mc::SetupSysEx setupSysEx(setupPort);

// A new firmware proves itself before it is kept, else the previous one boots (ota/health.h).
MC_OTA_HEALTH();
// Updates over SysEx on the configuration port (ota/receiver.h), signed, checked, then confirmed.
MC_OTA_UPDATES("protocell", 7);

// ---- the console: UART0 (pins 43 and 44) and the USB-C's serial port, the same lines on both ---------------------
static SemaphoreHandle_t printing = nullptr;
static void print(const char* line) {
  xSemaphoreTake(printing, portMAX_DELAY);
  Serial.println(line);
  if (usbSerial) usbSerial.println(line);
  xSemaphoreGive(printing);
}
static mc::rt::Console console("protocell", print);
static mc::rt::Probe probe(console);

// ---- messages to the engines -------------------------------------------------------------------------------------
static QueueHandle_t injected = nullptr;  // from the console, the button, the test: handed to the midi task
static mc::engine::Port ports[] = {{audio::stage.events(0), audio::stage.clock()}, {audio::stage.events(1), audio::stage.clock()}, {audio::stage.events(2), audio::stage.clock()},
                                   {audio::stage.events(3), audio::stage.clock()}, {audio::stage.events(audio::STAGE_OWN), audio::stage.clock()}};
static_assert(PARTS == 4 && sizeof(ports) / sizeof(ports[0]) == audio::STAGE_OWN + 1, "a port for every part, then the sine's");
static std::atomic<uint32_t> lost{0}, playedAtMs{0};
static std::atomic<uint8_t> playedNote{0};
static HeldNotes notesHeld;  // for the LED; written by the midi task

static void inject(const mc::MidiMsg& m) {
  if (xQueueSend(injected, &m, pdMS_TO_TICKS(5)) != pdTRUE) ++lost;
}
static constexpr uint8_t EVERYWHERE = 0xFF;  // the port of a message meant for every engine
static void silence() { inject(mc::MidiMsg::cc(1, 120, 0, EVERYWHERE)); }

// ============================================================================
// The control host: a control's value, by its index in the table. Set from the midi task or the loop.
// ============================================================================
static std::atomic<float> volume{0.7f};
static std::atomic<uint8_t> gain{GAIN_9DB}, engine{SLOT_CELLS}, keysAtOnce{8}, pinsTo{TO_ENGINE}, pinsChannel{1}, pinsPressure{PRESSURE_KEY}, pinChannel[board::PAD_COUNT] = {};
static Channels channels;
// How the pins strike (hands.h): before which instruments, and what the midi task sets its strikes to
static std::atomic<uint8_t> strikesBefore{STRIKE_NAUTILUS}, strikesPress{1}, strikesNear{4}, strikesScale{SCALE_MINOR_PENTATONIC}, strikesRoot{ROOT_D};
static std::atomic<float> strikesGhost{0.45f}, strikesStrum{28}, strikesBreath{1}, strikesDamp{0.3f}, strikesVary{0.7f};
static Recorder recorder;
static std::atomic<uint8_t> whole{0};  // the whole play chosen (plays.h), past WHOLES a song (songs.h), 0: none
static std::atomic<bool> nextWhole{false};  // a button asked for the next one: the loop's to do, which knows them
static bool restoring = false;  // what NVS kept is being set
// An instrument chosen by hand is what is to be heard: a whole play gives its place back
static void leaveWhole() {
  if (!restoring) whole = 0;
}
static std::atomic<uint8_t> nextOn{0};  // the channel a button takes to its next pattern: the loop's to do, which knows them
// Each engine at the level of the channel it is now: on any change of either
static void mixParts() {
  for (int p = 0; p < PARTS; ++p) audio::stage.setLevel(static_cast<size_t>(p), channels.gainOf(p));
}
static std::atomic<uint32_t> dirtyAtMs{0};  // something kept in NVS changed: saved 2 s after the last change

class Host : public mc::ControlHost {
public:
  float get(uint16_t i) override {
    switch (controlTable.at(i).nrpn) {
      case N_VOLUME: return volume;
      case N_GAIN: return gain;
      case N_ENGINE: return engine;
      case N_BPM: return clock::bpm;
      case N_PLAY: return clock::playing;
      case N_CLOCK_SOURCE: return clock::source;
      case N_CLICK: return clock::click;
      case N_MGMT_CHANNEL: return management();
      case N_INSTRUMENT: return channels.program(1);
      case N_KEYS: return keysAtOnce;
      case N_PINS_TO: return pinsTo;
      case N_PINS_CHANNEL: return pinsChannel;
      case N_PINS_PRESSURE: return pinsPressure;
      case N_RECORD: return recorder.channel;
      case N_WHOLE: return whole > WHOLES ? 0 : whole.load();
      case N_SONG: return whole > WHOLES ? whole - WHOLES : 0;
      case N_STEP: return recorder.step;
      case N_TOGGLE: return recorder.toggles;
      case N_PINS_LEARN: return static_cast<float>(sensing::learning + 1);
      case N_PINS_REACH: return sensing::reach;
      case N_STRIKES + 0: return strikesBefore;
      case N_STRIKES + 1: return strikesGhost;
      case N_STRIKES + 2: return strikesStrum;
      case N_STRIKES + 3: return strikesBreath;
      case N_STRIKES + 4: return strikesDamp;
      case N_STRIKES + 5: return strikesPress;
      case N_STRIKES + 6: return strikesNear;
      case N_STRIKES + 7: return strikesScale;
      case N_STRIKES + 8: return strikesRoot;
      case N_STRIKES + 9: return strikesVary;
      default:
        if (const int p = pinOf(controlTable.at(i)); p >= 0) {
          const sensing::Pin& pin = sensing::pins[p / 3];
          return p % 3 == 0 ? pin.plays : p % 3 == 1 ? pin.number : pin.way;
        }
        if (const int d = drumOf(controlTable.at(i)); d >= 0) return sensing::pins[d].drum;
        if (const int k = pinChannelOf(controlTable.at(i)); k >= 0) return pinChannel[k];
        if (const int ch = channelOf(controlTable.at(i)); ch > 0) return channels.program(ch);
        if (const int ch = levelOf(controlTable.at(i)); ch > 0) return channels.level(ch);
        if (const int ch = processorOf(controlTable.at(i)); ch > 0) return channels.processor(ch);
        if (const int ch = oneOf(controlTable.at(i), N_PATTERN); ch > 0) return channels.pattern(ch);
        if (const int ch = oneOf(controlTable.at(i), N_RUN); ch > 0) return channels.run(ch);
        if (const int ch = oneOf(controlTable.at(i), N_TRANSPOSE); ch > 0) return channels.transpose(ch);
        return isKnob(controlTable.at(i)) ? audio::parts[0].knob(controlTable.at(i).nrpn - N_KNOB) : 0;
    }
  }
  void set(uint16_t i, float v) override {
    if (i >= controlTable.size()) return;
    const mc::Control& c = controlTable.at(i);
    v = mc::clampControl(c, v);
    switch (c.nrpn) {
      case N_VOLUME: volume = v; break;
      case N_GAIN: gain = static_cast<uint8_t>(v); break;
      case N_ENGINE: engine = static_cast<uint8_t>(v); break;
      case N_BPM: clock::bpm = v; break;
      case N_PLAY:
        if (clock::source == CLOCK_OWN) clock::playing = v >= 0.5f;  // (a computer's clock is started and stopped there)
        break;
      case N_CLOCK_SOURCE:
        if (clock::source != static_cast<uint8_t>(v)) clock::playing = false;
        clock::source = static_cast<uint8_t>(v);
        break;
      case N_CLICK: clock::click = v >= 0.5f; break;
      case N_INSTRUMENT:
        if (!slots::holds(static_cast<int>(v))) return;  // (an empty slot: what plays stays)
        channels.set(1, static_cast<uint8_t>(v));
        leaveWhole();
        break;
      case N_WHOLE:  // (none of the one leaves the other be)
        if (v >= 1 || whole <= WHOLES) whole = static_cast<uint8_t>(v);
        break;
      case N_SONG:
        if (v >= 1) whole = static_cast<uint8_t>(WHOLES + v);
        else if (whole > WHOLES) whole = 0;
        break;
      case N_KEYS: keysAtOnce = static_cast<uint8_t>(v); break;
      case N_MGMT_CHANNEL: setManagement(static_cast<uint8_t>(v)); break;
      case N_PANIC:
        if (v >= 0.5f) silence();
        break;
      case N_RECORD: recorder.channel = static_cast<uint8_t>(v); break;
      case N_STEP: recorder.step = static_cast<uint8_t>(v); break;
      case N_TOGGLE: recorder.toggles = v >= 0.5f; break;
      case N_CLEAR_STEP: recorder.clearStep = v >= 0.5f; break;
      case N_CLEAR: recorder.clearAll = v >= 0.5f; break;
      case N_PINS_TO: pinsTo = static_cast<uint8_t>(v); break;
      case N_PINS_CHANNEL: pinsChannel = static_cast<uint8_t>(v); break;
      case N_PINS_PRESSURE: pinsPressure = static_cast<uint8_t>(v); break;
      case N_PINS_REACH: sensing::reach = v; break;
      case N_STRIKES + 0: strikesBefore = static_cast<uint8_t>(v); break;
      case N_STRIKES + 1: strikesGhost = v; break;
      case N_STRIKES + 2: strikesStrum = v; break;
      case N_STRIKES + 3: strikesBreath = v; break;
      case N_STRIKES + 4: strikesDamp = v; break;
      case N_STRIKES + 5: strikesPress = static_cast<uint8_t>(v); break;
      case N_STRIKES + 6: strikesNear = static_cast<uint8_t>(v); break;
      case N_STRIKES + 7: strikesScale = static_cast<uint8_t>(v); break;
      case N_STRIKES + 8: strikesRoot = static_cast<uint8_t>(v); break;
      case N_STRIKES + 9: strikesVary = v; break;
      case N_PINS_LEARN:
        if (v < 1) sensing::stop = true;  // (one under way ends, its pin as it was)
        else if (sensing::learning < 0 && sensing::wanted == sensing::PLAYING) sensing::learning = static_cast<int>(v) - 1;
        return;
      default:
        if (isKnob(c)) return audio::parts[0].turn(c.nrpn - N_KNOB, v);
        if (const int p = pinOf(c); p >= 0) {
          sensing::Pin& pin = sensing::pins[p / 3];
          const uint8_t n = static_cast<uint8_t>(v);
          if (p % 3 == 0) pin.plays = n;
          else if (p % 3 == 1) pin.number = n;
          else pin.way = n;
          break;
        }
        if (const int d = drumOf(c); d >= 0) {
          sensing::pins[d].drum = static_cast<uint8_t>(v);
          break;
        }
        if (const int k = pinChannelOf(c); k >= 0) {
          pinChannel[k] = static_cast<uint8_t>(v);
          break;
        }
        if (const int ch = channelOf(c); ch > 0) {
          const uint8_t program = static_cast<uint8_t>(v);
          if (program < AS_CHANNEL_1 && !slots::holds(program)) return;
          if (!channels.set(ch, program))
            return void(mc::logPrintf("channel %d: %u instruments play already, so it keeps channel 1's (set another channel's to 128 first)", ch, PARTS));
          leaveWhole();
          mixParts();
          break;
        }
        if (const int ch = levelOf(c); ch > 0) {
          channels.setLevel(ch, v);
          mixParts();
          break;
        }
        if (const int ch = processorOf(c); ch > 0) {
          channels.setProcessor(ch, static_cast<uint8_t>(v));
          break;
        }
        if (const int ch = oneOf(c, N_PATTERN); ch > 0) {
          channels.setPattern(ch, static_cast<uint8_t>(v));
          break;
        }
        if (const int ch = oneOf(c, N_RUN); ch > 0) {
          channels.setRun(ch, static_cast<uint8_t>(v));
          break;
        }
        if (const int ch = oneOf(c, N_TRANSPOSE); ch > 0) {
          channels.setTranspose(ch, static_cast<uint8_t>(v));
          break;
        }
        return;
    }
    if (c.flags & mc::CTL_PERSIST) dirtyAtMs = millis() | 1;
  }
  // The cells engine's bank: its instruments, each its knobs as written (none stores a value of its own). The slots a
  // host fills are programs too, named by the library's own messages.
  bool recall(uint8_t bank, uint8_t slot) override {
    if (bank != BANK_INSTRUMENTS || !slots::holds(slot)) return false;
    set(static_cast<uint16_t>(controlTable.indexOfNrpn(N_INSTRUMENT)), slot);
    return true;
  }
  bool storeRoutes() override { return dirtyAtMs = millis() | 1, true; }
  uint8_t slotCount(uint8_t bank) override { return bank == BANK_INSTRUMENTS ? instruments::COUNT : 0; }
  const char* slotName(uint8_t bank, uint8_t slot) override { return slot < slotCount(bank) ? instruments::NAMES[slot] : ""; }
  bool slotValue(uint8_t, uint8_t, uint16_t, float&) override { return false; }
  void versionBytes(uint8_t out[4]) override {
    int v[3] = {0, 0, 0};
    sscanf(PROTOCELL_VERSION, "%d.%d.%d", &v[0], &v[1], &v[2]);
    for (int k = 0; k < 3; ++k) out[k] = static_cast<uint8_t>(v[k] & 0x7F);
    out[3] = 0;
  }

private:
  static bool isKnob(const mc::Control& c) { return c.nrpn >= N_KNOB && c.nrpn < N_KNOB + KNOBS; }
  // A free pin's control: three times the pin's place, and which of its three; else -1
  static int pinOf(const mc::Control& c) { return c.nrpn >= N_PIN && c.nrpn < N_PIN + 3 * board::PAD_COUNT ? c.nrpn - N_PIN : -1; }
  static int drumOf(const mc::Control& c) { return c.nrpn >= N_DRUM && c.nrpn < N_DRUM + board::PAD_COUNT ? c.nrpn - N_DRUM : -1; }
  static int pinChannelOf(const mc::Control& c) { return c.nrpn >= N_PIN_CHANNEL && c.nrpn < N_PIN_CHANNEL + board::PAD_COUNT ? c.nrpn - N_PIN_CHANNEL : -1; }
  static int channelOf(const mc::Control& c) { return c.nrpn > N_PROGRAM && c.nrpn < N_PROGRAM + 16 ? c.nrpn - N_PROGRAM + 1 : 0; }
  static int levelOf(const mc::Control& c) { return c.nrpn >= N_LEVEL && c.nrpn < N_LEVEL + 16 ? c.nrpn - N_LEVEL + 1 : 0; }
  // The channel a control is of, where it is one of sixteen from `first` on; else 0
  static int oneOf(const mc::Control& c, uint16_t first) { return c.nrpn >= first && c.nrpn < first + 16 ? c.nrpn - first + 1 : 0; }
  static int processorOf(const mc::Control& c) { return c.nrpn >= N_PROCESSOR && c.nrpn < N_PROCESSOR + 16 ? c.nrpn - N_PROCESSOR + 1 : 0; }
  static uint8_t management();
  static void setManagement(uint8_t ch);
};

static Host host;
static mc::ControlProtocol protocol(controlTable, host);
uint8_t Host::management() { return protocol.managementChannel(); }
void Host::setManagement(uint8_t ch) { protocol.setManagementChannel(ch); }

static void setControl(uint16_t nrpn, float v) { host.set(static_cast<uint16_t>(controlTable.indexOfNrpn(nrpn)), v); }

// ---- NVS: every kept control's value beside its NRPN, which never changes: a control added since has its default -----
struct KeptValue {
  uint32_t nrpn;
  float v;
};

static void saveState() {
  KeptValue s[CONTROL_COUNT];
  size_t n = 0;
  for (uint16_t i = 0; i < CONTROL_COUNT; ++i)
    if (controlTable.at(i).flags & mc::CTL_PERSIST) s[n++] = {controlTable.at(i).nrpn, host.get(i)};
  store.putBytes("kept", s, n * sizeof(KeptValue));
  sensing::Kept k[board::PAD_COUNT];
  sensing::keep(k);
  store.putBytes("contact", k, sizeof(k));
  sensing::KeptBase bases[board::PAD_COUNT];
  sensing::keep(bases);
  store.putBytes("base", bases, sizeof(bases));
  sensing::KeptNear nears[board::PAD_COUNT];
  sensing::keep(nears);
  store.putBytes("near", nears, sizeof(nears));
  static uint8_t blob[mc::route::RouteTable::BLOB_MAX];
  store.putBytes("routes", blob, sensing::routes.save(blob, sizeof(blob)));
}

static void loadState() {
  restoring = true;
  for (uint16_t i = 0; i < CONTROL_COUNT; ++i)
    if (controlTable.at(i).flags & mc::CTL_PERSIST) host.set(i, controlTable.at(i).def);
  std::vector<KeptValue> s;
  store.readSession([&](Preferences& p) {
    s.resize(p.getBytesLength("kept") / sizeof(KeptValue));
    if (!s.empty()) p.getBytes("kept", s.data(), s.size() * sizeof(KeptValue));
  });
  sensing::Kept found[board::PAD_COUNT];
  const bool kept = store.getBytes("contact", found, sizeof(found));
  if (kept) sensing::restore(found);
  sensing::KeptBase bases[board::PAD_COUNT];
  if (store.getBytes("base", bases, sizeof(bases))) sensing::restore(bases);
  sensing::KeptNear nears[board::PAD_COUNT];
  if (store.getBytes("near", nears, sizeof(nears))) sensing::restore(nears);
  uint8_t before[16 * board::PAD_COUNT];  // (what the firmware before found, one way a pin: its ranges say nothing here)
  const bool finds = kept || store.getBytes("found", before, sizeof(before));  // saved by a firmware whose pins find their own way
  // (the channels' programs are given out anew: the drums' default could hold the engine a kept one needs)
  if (std::any_of(s.begin(), s.end(), [](const KeptValue& k) { return k.nrpn == N_PROGRAM + DRUM_CHANNEL - 1; }))
    for (int ch = 2; ch <= 16; ++ch) channels.set(ch, AS_CHANNEL_1);
  for (const KeptValue& k : s) {
    if (!finds && k.nrpn >= N_PIN && k.nrpn < N_PIN + 3 * board::PAD_COUNT && (k.nrpn - N_PIN) % 3 == 2) continue;  // (a way nobody chose)
    const int i = controlTable.indexOfNrpn(static_cast<uint16_t>(k.nrpn));
    if (i < 0 || !(controlTable.at(static_cast<uint16_t>(i)).flags & mc::CTL_PERSIST)) continue;
    // (a slot's program, kept by a firmware with fewer of its own)
    const bool program = k.nrpn == N_INSTRUMENT || (k.nrpn > N_PROGRAM && k.nrpn < N_PROGRAM + 16);
    const bool moved = program && k.v >= SLOT_FIRST - slots::moved && k.v + slots::moved <= PROGRAM_LAST;
    host.set(static_cast<uint16_t>(i), moved ? k.v + slots::moved : k.v);
  }
  static uint8_t blob[mc::route::RouteTable::BLOB_MAX];
  size_t n = 0;
  store.readSession([&](Preferences& p) {
    n = p.getBytesLength("routes");
    n = n && n <= sizeof(blob) ? p.getBytes("routes", blob, n) : 0;
  });
  if (n && !sensing::routes.load(blob, n)) mc::logPrintf("pins: the routes kept are for other inputs, none taken up");
  dirtyAtMs = slots::moved ? millis() | 1 : 0;
  restoring = false;
}

// ============================================================================
// MIDI, on the midi task
// ============================================================================
// What a measurement plays instead of what is set (the console's `engine` and `instrument` while a probe runs); -1: as set
static std::atomic<int> measuredEngine{-1}, measuredInstrument{-1};
static std::atomic<bool> measuredParts{false};  // every part, each on the channel after its number, with what `parts` gives it
static std::atomic<bool> testing{false};  // the hardware test runs: it plays the sine, whose cost its verdicts know

static uint8_t engineNow() { return testing ? SLOT_OWN : measuredEngine >= 0 ? static_cast<uint8_t>(measuredEngine.load()) : engine.load(); }

// The part a channel plays
static int partOf(int channel) { return measuredParts ? (channel - 1) % PARTS : channels.partOf(channel); }
// What a part is to have loaded; -1: nothing
static constexpr uint8_t PARTS_PROBED[PARTS] = {1, 3, 2, DRUM_PROGRAM};  // a bass, a pad, a lead and a kit
static int programOf(int part) { return measuredParts ? PARTS_PROBED[part] : part == 0 && measuredInstrument >= 0 ? measuredInstrument.load() : channels.programOf(part); }

// Something is measured: the keys reach the instruments themselves
static std::atomic<bool> measuring{false};

// The pins' strikes (hands.h), and the knobs their gestures lift
static Hands hands;
static void liftKnob(uint8_t channel, int k, float v) { audio::parts[partOf(channel)].lift(k, v); }

static void play(const mc::MidiMsg& m) {
  static uint8_t last = SLOT_CELLS, heard[16] = {};  // the engine, and the part each channel played last
  const uint8_t to = engineNow();
  const auto letGo = [](size_t port) {
    if (port < PARTS) processors::letGo(static_cast<int>(port));
    ports[port].send(mc::MidiMsg::cc(1, 123, 0));
  };
  if (to != last) {
    for (size_t p = 0; p < audio::STAGE_OWN && last == SLOT_CELLS; ++p) letGo(p);
    if (last == SLOT_OWN) letGo(audio::STAGE_OWN);
    last = to;
    notesHeld.clear();
  }
  if (m.port == EVERYWHERE) {
    notesHeld.clear();
    hands.clear(liftKnob);
    for (int p = 0; p < PARTS; ++p) processors::letGo(p);
    recorder.letAllGo();
    for (mc::engine::Port& p : ports) p.send(m);
    return;
  }
  const int ch = m.channel(), part = partOf(ch);
  // (a channel given another part since: what it held on the last one ends)
  if (heard[ch - 1] != part) letGo(heard[ch - 1]), notesHeld.take(mc::MidiMsg::cc(static_cast<uint8_t>(ch), 123, 0)), heard[ch - 1] = static_cast<uint8_t>(part);
  const bool written = to != SLOT_OWN && !measuring && part == recorder.part();
  if (m.isCc() && m.data1 >= 120) {
    processors::letGo(part);
    if (written) recorder.letAllGo();
  }
  // (a key written into the steps is the instrument's own; the pattern leaves it its first turn)
  if (written && m.isNoteOn()) processors::leave(part, m.data1, recorder.strike(m.data1, m.data2, processors::place(part)));
  else if (written && m.isNoteOff()) recorder.letGo(m.data1, processors::place(part));
  if (to == SLOT_OWN || measuring || written || !processors::note(part, m)) ports[to == SLOT_OWN ? audio::STAGE_OWN : static_cast<size_t>(part)].send(m);
  notesHeld.take(m);
  if (m.isNoteOn()) playedNote = m.data1, playedAtMs = millis() | 1;
}

// The channel whose settings a channel's notes play by: its own, or 1 where it has no instrument of its own
static int channelPlaying(int ch) { return ch > 1 && !channels.partOf(ch) ? 1 : ch; }

// A message as a player means it: from a host, or a pin
static void perform(const mc::MidiMsg& m) {
  const int ch = m.channel(), part = partOf(ch);
  if (m.isProgramChange()) return setControl(ch == 1 ? N_INSTRUMENT : static_cast<uint16_t>(N_PROGRAM + ch - 1), m.data1);
  if (m.isCc() && m.data1 == CC_VOLUME) {  // (the device's, or that of a channel's own instrument beside the others)
    const float v = m.data2 / 127.0f;
    return setControl(part ? static_cast<uint16_t>(N_LEVEL + ch - 1) : static_cast<uint16_t>(N_VOLUME), v);
  }
  if (m.isCc() && m.data1 >= CC_KNOB && m.data1 < CC_KNOB + KNOBS) return audio::parts[part].turn(m.data1 - CC_KNOB, m.data2 / 127.0f);
  if (m.isCc() && m.data1 == CC_WHOLE) {
    static Press press;
    if (press(m.data2)) nextWhole = true;
    return;
  }
  if (m.isCc() && m.data1 >= CC_RECORD && m.data1 <= CC_NEXT) {
    static Press press[CC_NEXT - CC_RECORD + 1];
    if (!press[m.data1 - CC_RECORD](m.data2)) return;
    if (m.data1 == CC_RECORD) return setControl(N_RECORD, recorder.channel == ch ? 0 : static_cast<float>(ch));
    if (m.data1 == CC_NEXT) return void(nextOn = static_cast<uint8_t>(ch));
    if (m.data1 == CC_PLAY) return setControl(N_PLAY, !clock::playing);
    return setControl(m.data1 == CC_CLEAR ? N_CLEAR : N_CLEAR_STEP, 1);
  }
  if (m.isCc() && m.data1 == CC_PATTERN) {
    if (m.data2 <= PATTERNS) setControl(static_cast<uint16_t>(N_PATTERN + channelPlaying(ch) - 1), m.data2);
    return;
  }
  play(m);
}

static void handleUsb(const mc::MidiMsg& m) {
  if (m.isRealtime()) return m.port == CONFIG_CABLE ? void() : clock::heard(m.status);
  if (protocol.handle(m) || m.port == CONFIG_CABLE) return;
  perform(m);
}

// The note a pin plays on the engine: its own, or its drum of the kit its channel plays
static uint8_t engineNote(int pin, int channel, uint8_t own) {
  const int part = partOf(channel);
  const loader::Loaded& l = loader::loaded[part];
  if (engineNow() != SLOT_CELLS || loader::busy(part) || !l.kit) return own;
  const int n = pins::drumNote(sensing::pins[pin].drum, l.notes, l.noteCount);
  return n < 0 ? own : static_cast<uint8_t>(n);
}

// The channel the pins strike as one instrument, 0 where each plays its own note: before nautilus, or every instrument
// that isn't a kit
static uint8_t struckChannel() {
  const uint8_t ch = pinsChannel, before = strikesBefore;
  const int part = partOf(ch);
  if (before == STRIKE_NONE || pinsTo == TO_USB || measuring || engineNow() != SLOT_CELLS || loader::busy(part) || loader::loaded[part].kit) return 0;
  return before == STRIKE_EVERY || programOf(part) == NAUTILUS ? ch : 0;
}
// The scales as coupled resonators' tunings, so a strike's tone has a fork of its own in any of them
static_assert(SCALES == mc::keys::MODE_COUNT && mc::cells::Instrument::Tuning::TONES == mc::keys::Mode::TONES, "a name and a fork for every tone");
struct Tunings {
  mc::cells::Instrument::Tuning of[SCALES];
  Tunings() {
    for (int s = 0; s < SCALES; ++s)
      for (int i = 0; i < mc::keys::Mode::TONES; ++i) of[s].tone[i] = static_cast<int8_t>(mc::keys::MODES[s].tone(i));
  }
};
static void serviceHands() {
  static const Tunings tunings;
  hands.strikes.set = {strikesGhost, strikesStrum, strikesBreath, strikesDamp, strikesVary};
  const uint8_t scale = strikesScale;
  const int root = fromD(strikesRoot);
  hands.scale(mc::keys::MODES[scale].scale(root), play, liftKnob);
  for (mc::cells::Engine& e : audio::parts) e.tune(&tunings.of[scale], root);
  hands.pressKnob = strikesPress, hands.nearKnob = strikesNear;
  hands.run(struckChannel(), millis(), play, liftKnob);
}

// What the pins play, to the engine, the computer or both. A note ends where it began, whatever was chosen since. The
// computer is sent a pin's own note, also while a kit is loaded here (pins.h Controller), on the same channel.
static void handlePin(mc::MidiMsg m) {
  static int playing[board::PAD_COUNT] = {-1, -1, -1, -1, -1, -1, -1};  // each pin's note on the engine
  static uint8_t on[board::PAD_COUNT] = {};                               // and its channel
  static int by[board::PAD_COUNT] = {-1, -1, -1, -1, -1, -1, -1};       // the note a hand is by, not on it, and its channel
  static uint8_t byOn[board::PAD_COUNT] = {};
  static_assert(board::PAD_COUNT == 7, "a note for every pin");
  const int pin = m.port;
  m.port = 0;
  const uint8_t to = pinsTo, channel = pinChannel[pin] ? pinChannel[pin].load() : pinsChannel.load();
  // (a key's pressure while the key is up: how near the hand is, to the engine alone; a key that starts ends it)
  const auto near = [](uint8_t ch, int note, uint8_t v) { play({0, static_cast<uint8_t>(0xA0 | mc::MidiMsg::chNib(ch)), static_cast<uint8_t>(note), v}); };
  static bool down[board::PAD_COUNT] = {};  // touched, whoever plays it
  if (m.isNoteOn() || m.isNoteOff()) down[pin] = m.isNoteOn();
  // (before an instrument they strike, the pins without a channel of their own are its; what one plays plainly ends so)
  if (hands.channel() && playing[pin] < 0 && by[pin] >= 0) near(byOn[pin], by[pin], 0), by[pin] = -1;
  const bool strikes = playing[pin] < 0 && (!pinChannel[pin] || hands.strikes.holds(pin)) && hands.take(pin, m, millis(), play);
  if (!strikes && m.type() == 0xA0 && !down[pin] && !(m.data2 && to == TO_USB)) {
    const int note = m.data2 ? engineNote(pin, channel, m.data1) : -1;
    if (by[pin] >= 0 && (note != by[pin] || channel != byOn[pin])) near(byOn[pin], by[pin], 0);
    if (note >= 0) near(channel, note, m.data2);
    by[pin] = note, byOn[pin] = channel;
    return;
  }
  if (!strikes && m.isNoteOff()) {
    if (playing[pin] >= 0) perform(mc::MidiMsg::noteOff(on[pin], static_cast<uint8_t>(playing[pin])));
    playing[pin] = -1;
  } else if (!strikes && to != TO_USB && m.isNoteOn()) {
    playing[pin] = engineNote(pin, channel, m.data1), on[pin] = channel;
    if (by[pin] >= 0) near(byOn[pin], by[pin], 0), by[pin] = -1;
    perform(mc::MidiMsg::noteOn(channel, static_cast<uint8_t>(playing[pin]), m.data2));
  } else if (to != TO_USB && m.isCc()) {
    perform(mc::MidiMsg::cc(channel, m.data1, m.data2));
  } else if (!strikes && m.type() == 0xA0 && playing[pin] >= 0) {
    play({0, static_cast<uint8_t>(0xA0 | mc::MidiMsg::chNib(on[pin])), static_cast<uint8_t>(playing[pin]), m.data2});
  }
  static pins::Controller computer;
  computer.take(pin, m, to != TO_ENGINE, channel, pinsPressure, [](const mc::MidiMsg& x) {
    const uint8_t bytes[3] = {x.status, x.data1, x.data2};
    usbMidi.writeOn(0, bytes, x.byteLength());
  });
}

// What a route sends, where the pins' own messages go
static void handleRouted(const mc::MidiMsg& m) {
  if (pinsTo != TO_USB) perform(m);
  if (pinsTo == TO_ENGINE) return;
  const uint8_t bytes[3] = {m.status, m.data1, m.data2};
  usbMidi.writeOn(0, bytes, m.byteLength());
}

static void midiTask(void*) {
  for (;;) {
    mc::MidiMsg m;
    TickType_t wait = 1;
    while (xQueueReceive(injected, &m, wait) == pdTRUE) play(m), wait = 0;
    serviceHands();
    while (xQueueReceive(sensing::out, &m, 0) == pdTRUE) {
      if (m.port != sensing::ROUTED) handlePin(m);
      else m.port = 0, handleRouted(m);
    }
    usbMidi.drain([](const mc::MidiMsg& in) { handleUsb(in); });
    static int recorded = -1;
    if (const int p = recorder.part(); p != recorded) {
      if (p >= 0) processors::letGo(p);  // (what its keys held: they are the instrument's now)
      recorded = p;
    }
    for (int p = 0; p < PARTS; ++p) {
      const int ch = channels.channelOf(p);
      // (recorded, it runs with the clock over C4, as its steps are written)
      if (p == recorded) processors::follow(p, RUN_TRANSPORT, TRANSPOSE_OFF);
      else processors::follow(p, channels.run(ch), channels.transpose(ch));
    }
    clock::service(ports[audio::STAGE_OWN], [](uint32_t n, double frame, double every) { processors::tick(n, frame, every), plays::tick(n, frame, every); });
    clock::keys = processors::play(ports, clock::running(), clock::told());
    // (the LED follows its first part)
    const bool over = plays::run(ports, clock::running(), measuring || engineNow() != SLOT_CELLS, clock::told(), [](int part, const mc::MidiMsg& m) {
      if (part == 0) playedNote = m.data1, playedAtMs = millis() | 1;
    });
    if (over && clock::source == CLOCK_OWN) clock::playing = false;
  }
}

// SysEx is answered in the loop: a manifest is many messages.
struct SysExRequest {
  uint8_t cable, len;
  uint8_t data[mc::SysExAssembler::CAP];
};
static_assert(mc::SysExAssembler::CAP <= 255, "a SysEx's length fits its byte");
static QueueHandle_t sysexQueue = nullptr;

static void queueSysEx(void*, const uint8_t* d, size_t n, uint8_t cable) {
  SysExRequest r;
  if (n > sizeof(r.data)) return;
  r.cable = cable;
  r.len = static_cast<uint8_t>(n);
  memcpy(r.data, d, n);
  xQueueSend(sysexQueue, &r, 0);
}

// ============================================================================
// The LED: the colour of the first note held, or just struck; else the sound's health. Late is red whatever plays.
// ============================================================================
static mc::out::Ws2812<1> led;
static const uint8_t* volatile ledHeld = nullptr;  // the hardware test's colour

static void serviceLed(uint32_t nowMs) {
  static uint32_t shown = UINT32_MAX, lastMs = 0;
  if (nowMs - lastMs < 20) return;
  lastMs = nowMs;
  uint8_t rgb[3] = {0, 0, 0};
  if (const uint8_t* held = ledHeld) {
    memcpy(rgb, held, 3);
  } else {
    const uint8_t level = 6;
    const int note = notesHeld.first() >= 0 ? notesHeld.first() : playedAtMs && nowMs - playedAtMs < 120 ? playedNote.load() : -1;
    const mc::rt::Health h = audio::i2s.running() ? audio::health.health() : mc::rt::Health::Late;
    if (h != mc::rt::Health::Ok) rgb[0] = level;                             // red: late (or no sound at all)
    if (h != mc::rt::Health::Late) rgb[1] = h == mc::rt::Health::Ok ? level : level / 2;  // green: well; amber: strained
    if (note >= 0 && h != mc::rt::Health::Late) ledColour(note, 40, rgb);
    if (recorder.part() >= 0 && note < 0 && h == mc::rt::Health::Ok) rgb[0] = 0, rgb[1] = rgb[2] = 8;  // cyan: keys are recorded
    if (sensing::phase == sensing::HANDS_OFF) rgb[0] = 12, rgb[1] = 0, rgb[2] = 12;  // violet: learning a pin, hands off
    else if (sensing::phase == sensing::TOUCH_IT) rgb[0] = rgb[1] = rgb[2] = 30;     // white: touch it now
    else if (loader::busy()) rgb[0] = rgb[1] = 0, rgb[2] = 12;                       // blue: an instrument is being built
  }
  const uint32_t colour = rgb[0] << 16 | rgb[1] << 8 | rgb[2];
  if (colour != shown && led.show(rgb)) shown = colour;
}

// ============================================================================
// The notes the device plays itself: the console's chords and the BOOT button's phrase
// ============================================================================

// The k-th of 32 notes, the first eight a spread chord; on a kit its k-th member (-1: it has no more)
static int noteOf(int k) {
  static constexpr uint8_t SPREAD[32] = {48, 55, 60, 64, 67, 71, 74, 79, 43, 52, 57, 62, 69, 76, 81, 84,
                                         45, 50, 53, 59, 65, 72, 77, 83, 41, 47, 56, 61, 66, 70, 75, 80};
  if (k < 0 || k >= 32) return -1;
  const loader::Loaded& l = loader::loaded[0];
  if (engineNow() != SLOT_CELLS || loader::busy(0) || !l.kit) return SPREAD[k];
  return k < l.noteCount ? l.notes[k] : -1;
}

// `count` notes held, those held already left as they are
static void holdChord(long count) {
  static uint8_t notes[32];
  static long held = 0;
  while (held > count && held > 0) inject(mc::MidiMsg::noteOff(1, notes[--held]));
  while (held < count && held < 32) {
    const int n = noteOf(static_cast<int>(held));
    if (n < 0) return;
    notes[held++] = static_cast<uint8_t>(n);
    inject(mc::MidiMsg::noteOn(1, static_cast<uint8_t>(n), 70));
  }
}

// BOOT: a tap plays a short phrase, two take the next instrument, a hold silences
static mc::in::Button button;

// The next one a button takes it to: the whole plays there are, then the songs, then none
static void choose(uint8_t w) {
  if (w > WHOLES) setControl(N_SONG, w - WHOLES);
  else if (w) setControl(N_WHOLE, w);
  else setControl(whole > WHOLES ? N_SONG : N_WHOLE, 0);
}
static uint8_t afterWhole(uint8_t w) {
  if (const uint8_t n = w < WHOLES ? slots::wholeAfter(w) : 0) return n;
  const uint8_t song = w > WHOLES ? w - WHOLES : 0;
  return song < songs::names.size() ? static_cast<uint8_t>(WHOLES + song + 1) : 0;
}

static void serviceButton(uint32_t nowMs, uint8_t gestures) {
  static constexpr uint8_t PHRASE[] = {60, 64, 67, 71, 74, 72};
  static constexpr int LENGTH = sizeof(PHRASE);
  static constexpr uint32_t STEP_MS = 160;
  static int at = -1, note = -1;
  static uint32_t nextMs = 0;
  const auto let = [&] {
    if (note >= 0) inject(mc::MidiMsg::noteOff(1, static_cast<uint8_t>(note)));
    note = -1;
  };
  // (a whole play chosen: a tap starts it or stops it)
  if (whole && gestures & mc::sig::G_TAP) return setControl(N_PLAY, !clock::playing);
  if (gestures & mc::sig::G_HOLD && clock::source == CLOCK_OWN && whole) clock::playing = false;
  if (gestures & mc::sig::G_DOUBLE) {
    let(), at = -1;
    // (the instruments, then the whole plays and the songs, then round)
    const int next = whole ? 0 : slots::after(channels.program(1));
    if (const uint8_t w = next ? 0 : afterWhole(whole)) choose(w);
    else setControl(N_INSTRUMENT, static_cast<float>(next));
  }
  if (gestures & mc::sig::G_TAP) let(), at = 0, nextMs = nowMs;
  if (gestures & mc::sig::G_HOLD) at = -1, note = -1, silence();
  if (at < 0 || static_cast<int32_t>(nowMs - nextMs) < 0) return;
  let();
  if (at == LENGTH) return void(at = -1);
  const loader::Loaded& l = loader::loaded[0];
  const bool kit = engineNow() == SLOT_CELLS && !loader::busy(0) && l.kit && l.noteCount;
  note = kit ? l.notes[at % l.noteCount] : PHRASE[at];
  ++at;
  inject(mc::MidiMsg::noteOn(1, static_cast<uint8_t>(note), 90));
  nextMs = nowMs + STEP_MS;
}

// ============================================================================
// The USB connection's losses, warned about on the console once it is back (its serial port goes with it) and counted
// by `usb`; the library's watch logs each (usb_watch.h).
// ============================================================================
static void serviceUsb(uint32_t nowMs) {
  static uint32_t told = 0;
  for (const sensing::Pin& p : sensing::pins)
    if (p.open) usbMidi.watch.touched(nowMs);
  if (usbMidi.watch.returns == told) return;
  told = usbMidi.watch.returns;
  console.printf("warning: the USB connection was lost for %lu ms%s (%lu times since the start)", static_cast<unsigned long>(usbMidi.watch.awayMs),
                 usbMidi.watch.byTouch ? " while the pins were touched" : "", static_cast<unsigned long>(usbMidi.watch.losses));
}

// ============================================================================
// The console's commands
// ============================================================================
static uint32_t messagesLost() { 
  uint32_t n = lost + sensing::lost;
  for (const mc::engine::Port& p : ports) n += p.dropped();
  return n;
}

static HardwareTest hardwareTest(console, {inject, [] { return static_cast<Gain>(gain.load()); }, [] { return volume.load(); },
                                           [](const uint8_t* rgb) { ledHeld = rgb; }, messagesLost});

static TaskHandle_t midiHandle = nullptr, loopHandle = nullptr;
static bool scanning = false;  // the pins read while a probe runs, for their cost

static mc::rt::Memory readMemory() {
  const TaskHandle_t tasks[] = {audio::task, midiHandle, loopHandle, loader::task, processors::task, sensing::task};
  return mc::rt::memory::read(tasks, 6);
}

// The meter has one reader at a time: the test's while it runs, the probe's while that does.
static bool meterBusy() {
  if (hardwareTest.running()) console.printf("the hardware test is measuring (test stop ends it)");
  else if (probe.running()) console.printf("a probe is measuring (probe stop ends it)");
  return hardwareTest.running() || probe.running();
}

// Every instrument asked for loaded; false when that took over 30 s
static bool awaitInstruments() {
  for (const uint32_t t0 = millis(); audio::i2s.running() && millis() - t0 < 30000; delay(5))
    if (!loader::service(programOf, slots::find)) return true;
  return false;
}

static void serviceProcessors() {
  processors::service([](int part) { return channels.processorOf(part); }, slots::findProcessor);
}

// Files of songs that came or went: the one chosen keeps its name, whatever its number is now, and is read again where
// one of them is its own
static void serviceSongs(uint32_t now) {
  if (!songs::settled(now)) return;
  const std::vector<std::string> touched = std::move(songs::touched);
  songs::touched.clear();
  if (whole <= WHOLES || whole != plays::slot) return;
  const std::string& name = plays::name;
  if (name.empty()) return plays::renew(whole);  // (it wasn't there: it may be now)
  const uint8_t n = songs::numberOf(name);
  if (!n) return setControl(N_SONG, 0);
  if (WHOLES + n != whole) plays::slot = static_cast<uint8_t>(WHOLES + n), setControl(N_SONG, n);
  if (std::find(touched.begin(), touched.end(), name) != touched.end()) plays::renew(whole);
}

// The whole play chosen taken up, or given up. Its tempo is the clock's from there, to be turned as any is.
static void serviceWhole() {
  if (nextWhole.exchange(false)) choose(afterWhole(whole));
  plays::service(
      whole,
      [](uint8_t w, std::string& name, std::vector<uint8_t>& code, std::string& why) {
        if (w > WHOLES) return songs::read(static_cast<uint8_t>(w - WHOLES), name, code, why);
        const mc::cells::library::Entry* e = slots::shelves.find(static_cast<uint16_t>(WHOLE_OF + w));
        return e && (name = e->name, slots::shelves.read(e->slot, code));
      },
      [](const mc::cells::play::Play* p, int first) {
        if (!p) return channels.ends(), mixParts();
        uint8_t channel[PARTS] = {};
        float level[PARTS] = {};
        for (size_t k = 0; k < p->parts.size() && k < PARTS; ++k) channel[k] = p->parts[k].channel, level[k] = p->parts[k].level / 255.0f;
        channels.plays(channel, level, first);
        mixParts();
        setControl(N_BPM, p->bpm);
      });
}

// The keys recorded written into their steps. A channel without an instrument of its own plays channel 1's, and is
// recorded as that; one whose notes pass nothing yet is given the sequencer.
static void serviceRecorder() {
  if (int ch = nextOn.exchange(0)) ch = channelPlaying(ch), setControl(static_cast<uint16_t>(N_PATTERN + ch - 1), slots::nextPattern(channels.pattern(ch)));
  if (const int ch = recorder.channel; ch > 1 && !channels.partOf(ch)) recorder.channel = 1;
  if (const int ch = recorder.channel; ch && !measuring && !channels.playing() && !channels.processor(ch)) setControl(static_cast<uint16_t>(N_PROCESSOR + ch - 1), PROCESS_SEQUENCER);
  const std::string why = recorder.service([](int ch) { return measuring || channels.playing() ? -1 : channels.partOf(ch); }, [](int ch, auto&& change) { return slots::edit(ch, change); });
  if (!why.empty()) console.printf("nothing is recorded: %s", why.c_str());
}

static void printInstrument(int part = 0) {
  if (loader::busy(part)) return console.printf("its instrument is being built");
  const loader::Loaded& l = loader::loaded[part];
  if (l.index < 0) return console.printf("no instrument is loaded");
  if (!l.error.empty()) return console.printf("instrument %d %s can't be played: %s", l.index, l.name.c_str(), l.error.c_str());
  console.printf("instrument %d %s, built in %lu ms; its tables and delay lines: %u KB in internal RAM, %u KB in PSRAM", l.index, l.name.c_str(),
                 static_cast<unsigned long>(l.buildMs), static_cast<unsigned>(l.fast / 1024), static_cast<unsigned>(l.slow / 1024));
  for (int k = 0; k < l.knobCount; ++k)
    console.printf("  knob %d (CC %d) %s %.2f", k + 1, CC_KNOB + k, l.knobs[k].c_str(), static_cast<double>(audio::parts[part].knob(k)));
  for (int k = 0; k < l.noteCount; ++k) console.printf("  drum on note %u", l.notes[k]);
}

// A free pin named as its GPIO; its place among them, or -1, said on the console
static int pinArg(const mc::rt::Console::Args& a, long& p) {
  if (a.count > 1 && a.num(1, p))
    for (int i = 0; i < board::PAD_COUNT; ++i)
      if (board::PADS[i] == p) return i;
  if (a.count > 1) console.printf("the free pins are %u to %u", board::PADS[0], board::PADS[board::PAD_COUNT - 1]);
  return -1;
}

static const mc::rt::Probe::Step SINE_STEPS[] = {
    {"silence", "off"}, {"1 voice", "chord 1"}, {"4 voices", "chord 4"}, {"8 voices", "chord 8"}, {"8 and touch", "scan on"},
};
static const mc::rt::Probe::Step NOTE_STEPS[] = {
    {"silence", "off"}, {"1 key", "chord 1"}, {"4 keys", "chord 4"}, {"8 keys", "chord 8"}, {"8 and touch", "scan on"},
    {"12 keys", "scan off; chord 12"}, {"16 keys", "chord 16"}, {"20 keys", "chord 20"}, {"24 keys", "chord 24"}, {"32 keys", "chord 32"},
};
static const mc::rt::Probe::Step PART_STEPS[] = {
    {"silence", "off"}, {"1 with 2 keys", "parts 1 2"}, {"2 with 2 keys", "parts 2 2"}, {"3 with 2 keys", "parts 3 2"}, {"4 with 2 keys", "parts 4 2"},
    {"4 with 3 keys", "parts 4 3"}, {"and touch", "scan on"},
};
static mc::rt::Probe::Step seedSteps[1 + instruments::COUNT];
static char seedCommands[instruments::COUNT][48];

// What a reading of the load was taken of: the whole play chosen, if one is, and the instrument on each engine
static void sayPlaying(mc::rt::Console& c) {
  if (whole) c.printf("playing: %s, %s; the clock %s", plays::called(whole).c_str(), plays::name.c_str(), clock::running() ? "runs" : "stands");
  else c.printf("playing: no whole play, the channels' own instruments; the clock %s", clock::running() ? "runs" : "stands");
  for (int k = 0; k < static_cast<int>(PARTS); ++k)
    if (const loader::Loaded& l = loader::loaded[k]; l.index >= 0 && channels.programOf(k) >= 0)
      c.printf("  channel %d: %s, %d keys held, %d notes sounding", channels.channelOf(k), l.name.c_str(), audio::parts[k].held(), audio::parts[k].sounding());
}

// The whole play or song chosen taken up, and its instruments built
static void awaitWhole() {
  const uint32_t t0 = millis();
  for (serviceWhole(); (plays::slot != whole || !plays::built) && millis() - t0 < 30000; delay(2)) loader::service(programOf, slots::find), serviceWhole();
}
// What it is made of
static void printWhole() {
  if (!plays::error.empty()) return console.printf("%s can't be played: %s", plays::called(whole).c_str(), plays::error.c_str());
  if (!plays::play) return console.printf("it is being built");
  for (size_t k = 0; k < plays::play->parts.size(); ++k) {
    const mc::cells::play::Part& p = plays::play->parts[k];
    const std::string& why = loader::loaded[k].error;
    console.printf("  channel %u: %s, %lu notes%s%s", p.channel, p.name.c_str(), static_cast<unsigned long>(p.count), why.empty() ? "" : "; silent: ", why.c_str());
  }
  console.printf("%.0f beats at %.0f a minute, %s; the clock %s", static_cast<double>(plays::play->length) / plays::play->ticks, static_cast<double>(plays::play->bpm),
                 plays::play->loops ? "round and round" : "once", clock::playing ? "runs" : "stands (play start)");
}

static void addCommands() {
  console.add("load", "", "what the audio task's blocks cost since the last look", [](const mc::rt::Console::Args&) {
    if (meterBusy()) return;
    mc::rt::Report r;
    audio::take(r);
    mc::rt::printReport(console, r);
    mc::rt::printStalls(console, audio::sound);
    mc::rt::printGovernor(console, audio::health);
    console.printf("engines: %lu messages late, %lu lost; the limiter turned down %.1f dB at most", static_cast<unsigned long>(audio::stage.stats().late),
                   static_cast<unsigned long>(messagesLost()), -20.0 * log10f(audio::output.takeReduction()));
    const mc::cells::Engine::Stats c = audio::takeStats();
    console.printf("cells: %d keys held, %d notes sounding; %lu keys pressed, each %lu us (at most %lu; a release %lu); a key waited %lu ms at most; %lu let go for room, %lu events lost",
                   audio::held(), audio::sounding(), static_cast<unsigned long>(c.presses), static_cast<unsigned long>(c.pressMeanUs),
                   static_cast<unsigned long>(c.pressWorstUs), static_cast<unsigned long>(c.releaseWorstUs), static_cast<unsigned long>(c.waitedMs),
                   static_cast<unsigned long>(c.stolen), static_cast<unsigned long>(c.lost));
    audio::stage.resetStats();
    sayPlaying(console);
  });
  console.add("mem", "", "the memory, and what changed since the last look", [](const mc::rt::Console::Args&) {
    static mc::rt::Memory last;
    static bool looked = false;
    const mc::rt::Memory m = readMemory();
    mc::rt::printMemory(console, m, looked ? &last : nullptr);
    last = m, looked = true;
  });
  console.add("note", "N [VELOCITY]", "plays note N for half a second", [](const mc::rt::Console::Args& a) {
    long n = 60, v = 100;
    a.num(1, n), a.num(2, v);
    inject(mc::MidiMsg::noteOn(1, static_cast<uint8_t>(n), static_cast<uint8_t>(v)));
    delay(500);
    inject(mc::MidiMsg::noteOff(1, static_cast<uint8_t>(n)));
  });
  console.add("chord", "N (0-32)", "holds N notes until the next chord", [](const mc::rt::Console::Args& a) {
    long n = 0;
    a.num(1, n);
    holdChord(n);
  });
  console.add("off", "", "all sound off", [](const mc::rt::Console::Args&) {
    holdChord(0);
    silence();
    // (measuring silence: until every echo and room has rung out, at most 10 s)
    if (probe.running())
      for (const uint32_t t0 = millis(); delay(50), audio::awake() && millis() - t0 < 10000;) {}
  });
  console.add("engine", "[cells|sine]", "which engine the notes play", [](const mc::rt::Console::Args& a) {
    const int to = a.is(1, "cells") ? SLOT_CELLS : a.is(1, "sine") ? SLOT_OWN : -1;
    if (to >= 0) holdChord(0);
    if (to >= 0 && probe.running()) measuredEngine = to;
    else if (to >= 0) setControl(N_ENGINE, static_cast<float>(to));
    console.printf("engine %s", engineNow() == SLOT_CELLS ? "cells" : "sine");
  });
  console.add("instrument", "[N|NAME|list]", "channel 1's cells instrument, its knobs or its drums", [](const mc::rt::Console::Args& a) {
    if (a.is(1, "list")) {
      int k = 0;
      do console.printf("instrument %d %s%s", k, slots::nameOf(k).c_str(), k < SLOT_FIRST ? "" : " (from a host)");
      while ((k = slots::after(k)) != 0);
      return console.printf("%lu KB free for more", static_cast<unsigned long>(slots::shelf.freeBytes() / 1024));
    }
    long n = -1;
    if (a.count > 1 && !a.num(1, n))
      for (int k = 0; k <= PROGRAM_LAST; ++k)
        if (slots::holds(k) && a.is(1, slots::nameOf(k).c_str())) n = k;
    if (a.count > 1) {
      if (n > PROGRAM_LAST || !slots::holds(static_cast<int>(n))) return console.printf("instrument takes a number or a name (instrument list)");
      holdChord(0);
      if (probe.running()) measuredInstrument = static_cast<int>(n);
      else setControl(N_INSTRUMENT, static_cast<float>(n));
      if (!awaitInstruments()) console.printf("instrument %ld can't be loaded: %s plays on", n, loader::loaded[0].name.c_str());
      if (probe.running()) return;
    }
    printInstrument();
  });
  console.add("channel", "[1-16 [N|NAME|off]]", "the instrument a channel plays; off: channel 1's", [](const mc::rt::Console::Args& a) {
    long ch = 0, n = -1;
    if (a.count > 1 && (!a.num(1, ch) || ch < 1 || ch > 16)) return console.printf("channel takes a number from 1 to 16");
    if (a.count > 2) {
      if (a.is(2, "off") && ch > 1) n = AS_CHANNEL_1;
      else if (!a.num(2, n))
        for (int k = 0; k <= PROGRAM_LAST; ++k)
          if (slots::holds(k) && a.is(2, slots::nameOf(k).c_str())) n = k;
      if (n < 0 || n > (ch > 1 ? AS_CHANNEL_1 : PROGRAM_LAST) || (n < AS_CHANNEL_1 && !slots::holds(static_cast<int>(n))))
        return console.printf("channel %ld takes a number or a name (instrument list)%s", ch, ch > 1 ? ", or off" : "");
      setControl(ch == 1 ? N_INSTRUMENT : static_cast<uint16_t>(N_PROGRAM + ch - 1), static_cast<float>(n));
      if (channels.program(static_cast<int>(ch)) != n) return console.printf("channel %ld: %u instruments play already; `channel N off` frees one", ch, PARTS);
      awaitInstruments();
    }
    if (ch) return printInstrument(partOf(static_cast<int>(ch)));
    for (int k = 1; k <= 16; ++k)
      if (k == 1 || partOf(k)) console.printf("channel %d: %d %s", k, channels.program(k), slots::nameOf(channels.program(k)).c_str());
    console.printf("every other channel plays channel 1's");
  });
  console.add("processor", "[1-16 off|sequencer]", "what a channel's keys play instead of single notes, in time with the clock", [](const mc::rt::Console::Args& a) {
    long ch = 0;
    if (a.count > 1) {
      int which = -1;
      for (int k = 0; k < PROCESSES; ++k)
        if (strcasecmp(a[2], PROCESSORS[k]) == 0) which = k;
      if (!a.num(1, ch) || ch < 1 || ch > 16 || which < 0) return console.printf("processor takes a channel from 1 to 16, then off or sequencer (its steps drawn on a computer)");
      setControl(static_cast<uint16_t>(N_PROCESSOR + ch - 1), static_cast<float>(which));
      if (ch > 1 && !partOf(static_cast<int>(ch))) return console.printf("channel %ld plays channel 1's instrument, and what that has before it, until it is given one of its own", ch);
      const int part = partOf(static_cast<int>(ch));
      const processors::Place& at = processors::places[part];
      const auto settled = [&] {
        const processors::State s = at.state;
        return at.slot == channels.processorOf(part) && (s == processors::State::Ready || s == processors::State::Empty);
      };
      for (const uint32_t t0 = millis(); millis() - t0 < 5000 && !settled(); delay(5)) serviceProcessors();
    }
    for (int part = 0; part < PARTS; ++part) {
      processors::Place& at = processors::places[part];
      const int c = channels.channelOf(part);
      if (!c || !channels.processor(c)) continue;
      if (!processors::on(part)) {
        console.printf("channel %d: %s, %s", c, at.name.empty() ? PROCESSORS[channels.processor(c)] : at.name.c_str(), at.error.empty() ? "being built" : at.error.c_str());
        continue;
      }
      const uint32_t n = at.windows, mean = n ? static_cast<uint32_t>(at.us / n) : 0;
      console.printf("channel %d: %s, built in %lu ms; since the last look %lu windows planned in %.1f ms each, %.1f at worst, %lu late", c, at.name.c_str(),
                     static_cast<unsigned long>(at.buildMs), static_cast<unsigned long>(n), mean / 1000.0, at.worstUs / 1000.0, static_cast<unsigned long>(at.late));
      at.windows = at.worstUs = at.late = 0, at.us = 0;
    }
    if (std::none_of(processors::places, processors::places + PARTS, [](const processors::Place& p) { return p.slot != 0; })) console.printf("every channel plays its keys as they are");
  });
  console.add("run", "[1-16 transport|gate|trigger [off|beat|bar|loop|chord]]", "how a channel's processor is run, and when it is transposed to the key held", [](const mc::rt::Console::Args& a) {
    long ch = 0;
    if (a.count > 1) {
      int by = -1, over = a.count > 3 ? -1 : 0;
      for (int k = 0; k < RUNS; ++k)
        if (strcasecmp(a[2], RUN_BY[k]) == 0) by = k;
      for (int k = 0; a.count > 3 && k < TRANSPOSES; ++k)
        if (strcasecmp(a[3], TRANSPOSE[k]) == 0) over = k;
      if (!a.num(1, ch) || ch < 1 || ch > 16 || by < 0 || over < 0) return console.printf("run takes a channel from 1 to 16, transport, gate or trigger, then off, beat, bar, loop or chord");
      setControl(static_cast<uint16_t>(N_RUN + ch - 1), static_cast<float>(by));
      if (a.count > 3) setControl(static_cast<uint16_t>(N_TRANSPOSE + ch - 1), static_cast<float>(over));
    }
    for (int k = 1; k <= 16; ++k)
      if (k == ch || channels.processor(k)) console.printf("channel %d: run by %s, transposed: %s", k, RUN_BY[channels.run(k)], TRANSPOSE[channels.transpose(k)]);
  });
  console.add("step", "1-16 [N off|NOTE... | long N]", "a channel's sequence, or step N of it set to notes in semitones over the key held", [](const mc::rt::Console::Args& a) {
    long ch = 0, n = 0, note[mc::cells::steps::NOTES_MOST] = {};
    const bool off = a.is(3, "off"), length = a.is(2, "long");
    int notes = 0;
    bool fine = a.num(1, ch) && ch >= 1 && ch <= 16;
    if (a.count > 2) fine = fine && a.count > 3 && a.num(length ? 3 : 2, n) && n >= 1 && n <= mc::cells::steps::MOST;
    if (a.count > 3 && !off && !length)
      for (; fine && notes + 3 < a.count; ++notes) fine = notes < mc::cells::steps::NOTES_MOST && a.num(notes + 3, note[notes]) && note[notes] >= -48 && note[notes] <= 48;
    if (!fine) return console.printf("step takes a channel from 1 to 16; then a step from 1 to 32 and off, or its notes from -48 to 48; or long and how many steps");
    const uint32_t t0 = micros();
    char said[mc::cells::steps::MOST + 1][28] = {};
    bool none = false;
    const std::string why = slots::edit(static_cast<int>(ch), [&](mc::cells::steps::Sequence& s) {
      if (length) {
        // (longer, it comes round again, as it is heard)
        for (int k = s.size; k < n; ++k) s.steps[k] = s.steps[k % s.size];
        s.size = static_cast<int>(n);
      } else if (n > s.size) {
        none = true;
      } else if (n) {
        mc::cells::steps::Step& x = s.steps[n - 1];
        x.count = 0;
        for (int k = 0; k < notes; ++k) x.add(static_cast<int>(note[k]));
      }
      for (int i = 0; i < s.size; ++i) {
        int at = snprintf(said[i], sizeof(said[i]), "%d:", i + 1);
        for (int k = 0; k < s.steps[i].count && at < static_cast<int>(sizeof(said[i])); ++k) at += snprintf(said[i] + at, sizeof(said[i]) - at, "%s%d", k ? "," : "", s.steps[i].notes[k]);
        if (!s.steps[i].count) snprintf(said[i] + at, sizeof(said[i]) - at, "~");
      }
      return n > 0 && !none;
    });
    const uint32_t us = micros() - t0;
    if (!why.empty()) return console.printf("channel %ld: %s", ch, why.c_str());
    if (none) return console.printf("channel %ld's sequence has no step %ld", ch, n);
    for (int i = 0; said[i][0]; i += 8) {
      char line[8 * sizeof(said[0]) + 8] = "";
      for (int k = 0; k < 8 && said[i + k][0]; ++k) strlcat(line, " ", sizeof(line)), strlcat(line, said[i + k], sizeof(line));
      console.printf(" %s", line);
    }
    if (n) console.printf("written in %lu ms; `processor` says how long it took to build", static_cast<unsigned long>(us / 1000));
    if (!channels.processor(static_cast<int>(ch))) console.printf("nothing plays it yet: processor %ld sequencer", ch);
  });
  console.add("pattern", "[1-16 0-16|next|store 1-16|clear]", "which pattern a channel plays (0: its own), a copy of it put in the bank, or it emptied", [](const mc::rt::Console::Args& a) {
    static const char* const TAKES = "pattern takes a channel from 1 to 16, then a pattern from 0 to 16, next, store and one from 1 to 16, or clear";
    long ch = 0, n = -1;
    if (a.count > 1) {
      if (!a.num(1, ch) || ch < 1 || ch > 16) return console.printf(TAKES);
      const uint16_t control = static_cast<uint16_t>(N_PATTERN + ch - 1), slot = static_cast<uint16_t>(PROCESSOR_OF + ch);
      if (a.is(2, "next")) {
        setControl(control, slots::nextPattern(channels.pattern(static_cast<int>(ch))));
      } else if (a.is(2, "clear")) {
        const uint16_t played = slots::shelves.of(slot);
        if (!slots::shelves.erase(played)) return console.printf("it can't be emptied");
        processors::renew(played);
      } else if (a.is(2, "store") && a.num(3, n) && n >= 1 && n <= PATTERNS) {
        std::vector<uint8_t> code;
        const std::string name = slots::findProcessor(slot, code);
        const uint16_t to = static_cast<uint16_t>(PATTERN_OF + n);
        if (code.empty() || !slots::shelves.write(to, name, code)) return console.printf("it can't be stored");
        processors::renew(to);
      } else if (a.num(2, n) && n >= 0 && n <= PATTERNS) {
        setControl(control, static_cast<float>(n));
      } else {
        return console.printf(TAKES);
      }
      if (!channels.processor(static_cast<int>(ch))) console.printf("nothing plays it yet: processor %ld sequencer", ch);
      serviceProcessors();
    }
    for (int k = 1; k <= PATTERNS; ++k)
      if (const mc::cells::library::Entry* e = slots::shelves.find(static_cast<uint16_t>(PATTERN_OF + k)))
        console.printf("pattern %d: %s, %lu bytes", k, e->name.c_str(), static_cast<unsigned long>(e->size));
    for (int c = 1; c <= 16; ++c)
      if (c == ch || channels.processor(c))
        console.printf("channel %d plays %s%s%s", c, channels.pattern(c) ? "pattern " : "its ", channels.pattern(c) ? PATTERN_NAMES[channels.pattern(c)] : "own",
                       processors::before(channels.partOf(c)) ? ", once the one it is on comes round" : "");
  });
  console.add("play", "[0-16|start|stop|clear]", "a whole play a computer sent, and starts or stops it; 0: none", [](const mc::rt::Console::Args& a) {
    long n = -1;
    if (a.is(1, "start") || a.is(1, "stop")) setControl(N_PLAY, a.is(1, "start"));
    else if (a.is(1, "clear") && whole && whole <= WHOLES) slots::shelves.erase(static_cast<uint16_t>(WHOLE_OF + whole)), setControl(N_WHOLE, 0);
    else if (a.count > 1 && (!a.num(1, n) || n < 0 || n > WHOLES)) return console.printf("play takes a number from 0 to %u, start, stop or clear", WHOLES);
    if (n > 0 && !slots::shelves.find(static_cast<uint16_t>(WHOLE_OF + n))) return console.printf("nothing was sent for play %ld", n);
    if (n >= 0) setControl(N_WHOLE, static_cast<float>(n));
    awaitWhole();
    for (int k = 1; k <= WHOLES; ++k)
      if (const mc::cells::library::Entry* e = slots::shelves.find(static_cast<uint16_t>(WHOLE_OF + k)))
        console.printf("play %d: %s, %lu bytes%s", k, e->name.c_str(), static_cast<unsigned long>(e->size), k == whole ? ", chosen" : "");
    if (whole > WHOLES) console.printf("%s is chosen", plays::called(whole).c_str());
    if (!whole) return console.printf("none is chosen: the channels play their own instruments");
    printWhole();
  });
  console.add("song", "[0-16]", "a song a computer sent as files, played by the clock as a whole play is; 0: none", [](const mc::rt::Console::Args& a) {
    long n = -1;
    if (a.count > 1 && (!a.num(1, n) || n < 0 || n > SONGS)) return console.printf("song takes a number from 0 to %u (play start, play stop run it)", SONGS);
    if (n > static_cast<long>(songs::names.size())) return console.printf("there is no song %ld", n);
    if (n >= 0) setControl(N_SONG, static_cast<float>(n)), awaitWhole();
    for (size_t k = 0; k < songs::names.size(); ++k) console.printf("song %u: %s%s", static_cast<unsigned>(k + 1), songs::names[k].c_str(), WHOLES + k + 1 == whole ? ", chosen" : "");
    if (songs::names.empty()) return console.printf("no song is here: a computer sends one as files");
    if (whole > WHOLES) printWhole();
  });
  console.add("record", "[1-16|off] [step 1-32] [toggle on|off] [clear [step]]", "keys written into a channel's steps", [](const mc::rt::Console::Args& a) {
    for (int k = 1; k < a.count; ++k) {
      long n = 0;
      if (a.is(k, "off")) setControl(N_RECORD, 0);
      else if (a.num(k, n) && n >= 1 && n <= 16) setControl(N_RECORD, static_cast<float>(n));
      else if (a.is(k, "step") && a.num(k + 1, n) && n >= 1 && n <= mc::cells::steps::MOST) setControl(N_STEP, static_cast<float>(n)), ++k;
      else if (a.is(k, "toggle") && (a.is(k + 1, "on") || a.is(k + 1, "off"))) setControl(N_TOGGLE, a.is(++k, "on"));
      else if (a.is(k, "clear")) {
        const bool one = a.is(k + 1, "step");
        serviceRecorder();  // (a channel named on the same line is taken up first)
        if (recorder.part() < 0) return console.printf("nothing is recorded, so nothing is cleared: record 1 clear");
        setControl(one ? N_CLEAR_STEP : N_CLEAR, 1), k += one;
      } else {
        return console.printf("record takes a channel from 1 to 16 or off, step and one from 1 to 32, toggle on or off, clear or clear step");
      }
    }
    serviceRecorder();
    if (recorder.part() < 0) console.printf("no keys are recorded");
    else console.printf("channel %u is recorded: %s", recorder.channel.load(), processors::place(recorder.part()) < 0 ? "the clock stands, so keys go on the step chosen" : "keys go on the step they are struck at");
    console.printf("step %u is chosen; a key on it %s", recorder.step.load(), recorder.toggles ? "takes its note off where it is there" : "adds its note");
  });
  console.add("parts", "1-4 KEYS", "that many instruments at once, KEYS held on each (a probe's step)", [](const mc::rt::Console::Args& a) {
    long count = 0, keys = 0;
    if (!probe.running()) return console.printf("parts is a step of a probe: probe parts");
    if (!a.num(1, count) || !a.num(2, keys) || count < 1 || count > PARTS || keys < 1 || keys > 8) return console.printf("parts takes 1 to %u and how many keys", PARTS);
    measuredParts = true;
    awaitInstruments();
    static constexpr uint8_t ROOTS[PARTS] = {36, 55, 72, 0};
    static constexpr uint8_t STEPS[8] = {0, 4, 7, 12, 16, 19, 24, 28};
    silence();
    for (int p = 0; p < count; ++p) {
      const loader::Loaded& l = loader::loaded[p];
      if (!l.error.empty()) console.printf("%s: %s", l.name.c_str(), l.error.c_str());
      for (int k = 0; k < keys && !(l.kit && k >= l.noteCount); ++k)
        inject(mc::MidiMsg::noteOn(static_cast<uint8_t>(p + 1), l.kit ? l.notes[k] : static_cast<uint8_t>(ROOTS[p] + STEPS[k]), 90));
    }
    console.printf("%ld of %u instruments; %u KB of internal RAM free, %u KB of PSRAM", count, PARTS, static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                   static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
  });
  console.add("knob", "N 0-100", "turns the instrument's knob N, in percent", [](const mc::rt::Console::Args& a) {
    long k, v;
    if (!a.num(1, k) || !a.num(2, v) || k < 1 || k > KNOBS) return console.printf("knob takes a number from 1 to %d and a percentage", KNOBS);
    setControl(static_cast<uint16_t>(N_KNOB + k - 1), v / 100.0f);
  });
  console.add("keys", "[1-32]", "how many keys sound at once", [](const mc::rt::Console::Args& a) {
    long n;
    if (a.num(1, n)) setControl(N_KEYS, static_cast<float>(n));
    console.printf("%d keys at once", keysAtOnce.load());
  });
  console.add("wait", "MS", "does nothing for a while (a measurement's steps)", [](const mc::rt::Console::Args& a) {
    long ms = 0;
    a.num(1, ms);
    delay(static_cast<uint32_t>(ms < 0 ? 0 : ms > 10000 ? 10000 : ms));
  });
  console.add("clock", "[start|stop] [own|usb] [40-240] [click on|off]", "the clock: its own tempo, or the computer's", [](const mc::rt::Console::Args& a) {
    for (int k = 1; k < a.count; ++k) {
      long n;
      if (a.is(k, "own") || a.is(k, "usb")) setControl(N_CLOCK_SOURCE, a.is(k, "usb") ? CLOCK_USB : CLOCK_OWN);
      else if (a.is(k, "start") || a.is(k, "stop")) setControl(N_PLAY, a.is(k, "start"));
      else if (a.is(k, "click")) setControl(N_CLICK, a.is(++k, "on"));
      else if (a.num(k, n) && n >= 40 && n <= 240) setControl(N_BPM, static_cast<float>(n));
      else return console.printf("clock takes start, stop, own, usb, a tempo from 40 to 240, click on, click off");
    }
    delay(20);  // (taken up)
    const clock::Figures f = clock::take();
    const auto ms = [](double frames) { return frames * 1000 / audio::RATE; };
    const bool usb = clock::source == CLOCK_USB;
    console.printf("clock %s, %s, %.2f bpm, beat %lu, click %s", usb ? "from USB" : "its own", f.running ? "running" : "stopped", f.tempo,
                   static_cast<unsigned long>(f.position / mc::engine::Beat::PER_BEAT), clock::click ? "on" : "off");
    if (f.ticks) console.printf("  %lu ticks since the last look, each told %.1f ms ahead or more", static_cast<unsigned long>(f.ticks), ms(f.least));
    if (usb && !f.wander.ticks) console.printf("  no clock from the computer to speak of yet");
    else if (usb) console.printf("  the computer's ticks come %.2f ms off its beat on average, %.2f at worst, of %lu", ms(f.wander.mean), ms(f.wander.worst), static_cast<unsigned long>(f.wander.ticks));
  });
  console.add("volume", "[0-100]", "the volume, in percent", [](const mc::rt::Console::Args& a) {
    long v;
    if (a.num(1, v)) setControl(N_VOLUME, v / 100.0f);
    console.printf("volume %.0f", static_cast<double>(volume * 100));
  });
  console.add("gain", "[3|9|12]", "the amplifier's gain, in dB", [](const mc::rt::Console::Args& a) {
    long v;
    if (a.num(1, v))
      for (uint8_t g = 0; g < 3; ++g)
        if (GAIN_DB[g] == v) setControl(N_GAIN, g);
    console.printf("gain %d dB, no sample above %.1f dB of full scale", GAIN_DB[gain], 20.0 * log10f(ceilingFor(static_cast<Gain>(gain.load()))));
  });
  console.add("pin", "[7-13 [off|note N|cc N] [drum N] [channel N] [auto|touch|charge|resistance]]", "what the free pins play and how each is read", [](const mc::rt::Console::Args& a) {
    long p = 0;
    const int i = pinArg(a, p);
    if (a.count > 1 && i < 0) return;
    for (int k = 2; k < a.count; ++k) {
      long n = -1;
      const bool note = a.is(k, "note"), cc = a.is(k, "cc");
      const uint16_t at = static_cast<uint16_t>(N_PIN + 3 * i);
      int way = -1;
      for (int w = 0; w <= WAY_AUTO; ++w)
        if (strcasecmp(a[k], PIN_WAYS[w]) == 0) way = w;
      if (a.is(k, "off")) setControl(at, PLAYS_OFF);
      else if (way >= 0) setControl(static_cast<uint16_t>(at + 2), static_cast<float>(way)), sensing::pins[i].renew = true;
      else if ((note || cc) && a.num(k + 1, n) && n >= 0 && n <= 127) setControl(static_cast<uint16_t>(at + 1), static_cast<float>(n)), setControl(at, note ? PLAYS_NOTE : PLAYS_CC), ++k;
      else if (a.is(k, "drum") && a.num(k + 1, n) && n >= 1 && n <= DRUMS) setControl(static_cast<uint16_t>(N_DRUM + i), static_cast<float>(n)), ++k;
      else if (a.is(k, "channel") && a.num(k + 1, n) && n >= 0 && n <= 16) setControl(static_cast<uint16_t>(N_PIN_CHANNEL + i), static_cast<float>(n)), ++k;
      else return console.printf("pin %ld takes off, note N, cc N, drum N, channel N (0: the pins' own), auto, touch, charge or resistance", p);
    }
    if (a.count > 2) delay(100);  // (read anew)
    for (int k = 0; k < board::PAD_COUNT; ++k) {
      if (i >= 0 && k != i) continue;
      const sensing::Pin& pin = sensing::pins[k];
      const uint8_t way = pin.wayNow();
      const float range = pin.full[way], full = range > 0 ? expf(pin.falls && way == static_cast<uint8_t>(mc::sig::Way::Resistance) ? -range : range) : 0;
      console.printf("pin %-2u %s %u, on a kit drum %u, channel %u: %.0f counts, %.3f us, %.4g ohms, %.0f%%; by %s%s, where a full touch is %.2f times its rest, from %u touches", board::PADS[k], PIN_PLAYS[pin.plays], pin.number.load(),
                     pin.drum.load(), pinChannel[k] ? pinChannel[k].load() : pinsChannel.load(), static_cast<double>(pin.reading[0]), static_cast<double>(pin.reading[1]), static_cast<double>(pin.reading[2]), static_cast<double>(pin.amount * 100),
                     PIN_WAYS[way], pin.way == WAY_AUTO ? " most (found)" : " alone", static_cast<double>(full), pin.touches[way].load());
    }
  });
  console.add("pins", "[engine|usb|both] [channel 1-16] [pressure off|key|channel]", "where the pins play, and what the computer is sent", [](const mc::rt::Console::Args& a) {
    for (int k = 1; k < a.count; ++k) {
      long n;
      const int to = a.is(k, "engine") ? TO_ENGINE : a.is(k, "usb") ? TO_USB : a.is(k, "both") ? TO_BOTH : -1;
      const int pressure = !a.is(k, "pressure") ? -1 : a.is(k + 1, "off") ? PRESSURE_OFF : a.is(k + 1, "key") ? PRESSURE_KEY : a.is(k + 1, "channel") ? PRESSURE_CHANNEL : -1;
      if (to >= 0) setControl(N_PINS_TO, static_cast<float>(to));
      else if (pressure >= 0) setControl(N_PINS_PRESSURE, static_cast<float>(pressure)), ++k;
      else if (a.is(k, "channel") && a.num(k + 1, n) && n >= 1 && n <= 16) setControl(N_PINS_CHANNEL, static_cast<float>(n)), ++k;
      else return console.printf("pins takes engine, usb or both, channel N, and pressure off, key or channel");
    }
    console.printf("the pins play: %s; on channel %u, pressure over USB: %s", PINS_TO[pinsTo], pinsChannel.load(), PINS_PRESSURE[pinsPressure]);
  });
  console.add("reach", "[0-100]", "how far off the pins feel a hand, in percent", [](const mc::rt::Console::Args& a) {
    long n = 0;
    if (a.num(1, n)) setControl(N_PINS_REACH, static_cast<float>(n) / 100);
    console.printf("reach %d%%; what each pin reads above its rest, from the least that counts as a hand to just before a touch:", static_cast<int>(sensing::reach * 100 + 0.5f));
    for (int i = 0; i < board::PAD_COUNT; ++i) {
      const auto& p = sensing::pins[i];
      console.printf("  pin %-2u %.2f to %.2f%%, from %u touches; %u beside other pins and %u with no hand seen coming taught nothing; a hand is at %.2f", board::PADS[i], static_cast<double>(100 * expm1f(p.nearFar)),
                     static_cast<double>(100 * expm1f(p.nearTop)), p.nearTouches.load(), p.nearBeside.load(), p.nearUnseen.load(), static_cast<double>(p.open ? 0 : p.press.load()));
    }
  });
  console.add("strikes", "[off|nautilus|every] [ghost|breath|damp|vary 0-100] [strum MS] [press|near KNOB] [scale 1-7] [root C-B]", "how the pins strike an instrument, on which tones, and the knobs their gestures lift", [](const mc::rt::Console::Args& a) {
    static const char* const NAMED[] = {"ghost", "strum", "breath", "damp", "press", "near"};
    for (int k = 1; k < a.count; ++k) {
      long n = 0;
      const int before = a.is(k, "off") ? STRIKE_NONE : a.is(k, "nautilus") ? STRIKE_NAUTILUS : a.is(k, "every") ? STRIKE_EVERY : -1;
      int which = -1;
      for (int w = 0; w < 6; ++w)
        if (a.is(k, NAMED[w])) which = w;
      if (before >= 0) setControl(N_STRIKES, static_cast<float>(before));
      else if (which >= 0 && a.num(k + 1, n)) setControl(static_cast<uint16_t>(N_STRIKES + 1 + which), which == 1 || which > 3 ? static_cast<float>(n) : static_cast<float>(n) / 100), ++k;
      else if (a.is(k, "vary") && a.num(k + 1, n)) setControl(N_STRIKES + 9, static_cast<float>(n) / 100), ++k;
      else if (a.is(k, "scale") && a.num(k + 1, n) && n >= 1 && n <= SCALES) setControl(N_STRIKES + 7, static_cast<float>(n - 1)), ++k;
      else if (const int root = a.is(k, "root") ? rootNamed(a.word[k + 1 < a.count ? k + 1 : k]) : -1; root >= 0) setControl(N_STRIKES + 8, static_cast<float>(root)), ++k;
      else {
        console.printf("strikes takes off, nautilus or every; ghost, breath, damp and vary a percentage, strum milliseconds, press and near a knob (0: none), root a tone as D or F#, scale:");
        for (int s = 0; s < SCALES; ++s) console.printf("  %d %s", s + 1, STRIKE_SCALES[s]);
        return;
      }
    }
    console.printf("the pins strike before: %s; ghost %d%%, strum %d ms, breath %d%%, damp %d%%; pressing lifts knob %u, a hand near knob %u", STRIKES_BEFORE[strikesBefore], static_cast<int>(strikesGhost * 100 + 0.5f),
                   static_cast<int>(strikesStrum), static_cast<int>(strikesBreath * 100 + 0.5f), static_cast<int>(strikesDamp * 100 + 0.5f), strikesPress.load(), strikesNear.load());
    console.printf("on the tones of %s %s (scale %d), varied %d%%", ROOTS[strikesRoot], STRIKE_SCALES[strikesScale], strikesScale + 1, static_cast<int>(strikesVary * 100 + 0.5f));
  });
  console.add("learn", "all|7-13", "all: where every pin rests, hands off; one: how it feels a touch, hands off, then a touch", [](const mc::rt::Console::Args& a) {
    long p = 0;
    if (meterBusy()) return;
    const int i = a.is(1, "all") ? sensing::EVERY : pinArg(a, p);
    if (i < 0) return;
    if (sensing::learning >= 0) return console.printf("learn: one is under way");
    setControl(N_PINS_LEARN, static_cast<float>(i + 1));
  });
  console.add("ways", "", "every pin read all three ways in turn, beside how it is read today: hands off, 10 s", [](const mc::rt::Console::Args&) {
    if (meterBusy()) return;
    if (!sensing::hold()) return console.printf("ways: the pins are still being read");
    ways::measure(console);  // (the loop lets go of the pins as it goes on)
  });
  console.add("scan", "on|off", "reads the free pins while a probe runs, for their cost", [](const mc::rt::Console::Args& a) { scanning = a.is(1, "on"); });
  console.add("usb", "", "how often the USB connection was lost", [](const mc::rt::Console::Args&) {
    const mc::UsbWatch& w = usbMidi.watch;
    console.printf("usb: lost %lu times since the start, %lu of them while the pins were touched; the last for %lu ms (log)",
                   static_cast<unsigned long>(w.losses), static_cast<unsigned long>(w.touchLosses), static_cast<unsigned long>(w.awayMs));
  });
  console.add("log", "", "what the firmware logged since the start", [](const mc::rt::Console::Args&) {
    String s;
    mc::log.dumpTo(s);
    console.raw(s.c_str());
  });
  console.add("test", "[NAME|list|stop]", "the hardware test, whole or one check of it", [](const mc::rt::Console::Args& a) {
    if (a.is(1, "list")) return hardwareTest.list();
    if (a.is(1, "stop")) return hardwareTest.stop();
    if (meterBusy()) return;
    if (!sensing::hold()) return console.printf("test: the pins are still being read");
    testing = true;  // (before its first note; the loop follows it from here)
    if (!audio::i2s.running()) return console.printf("test: there is no sound (log)");
    if (!hardwareTest.ready()) return console.printf("test: there was no memory for it at the start");
    if (!hardwareTest.start(a[1])) console.printf("test: no check \"%s\" (test list)", a[1]);
  });

  // What a span measured. "fit" is how many keys like these half a core holds, the cells bench's measure: the block's
  // time over silence's, shared among the keys held.
  static const char* const COLUMNS[] = {"keys", "mean us", "worst us", "load %", "underruns", "key us", "fit"};
  for (const char* c : COLUMNS) probe.columns[probe.columnCount++] = c;
  probe.settleMs = 500, probe.measureMs = 3000;
  probe.start = [] {
    mc::rt::Report r;
    audio::take(r);
  };
  probe.finish = [](const char* label, float* v) {
    static float silent = 0;
    mc::rt::Report r;
    if (!audio::take(r)) return;
    // (a step whose instrument didn't load has nothing to say: zeros, never another's figures under its name)
    if (measuredInstrument >= 0 && (loader::loaded[0].index != measuredInstrument || !loader::loaded[0].error.empty())) return;
    const float keys = engineNow() == SLOT_CELLS ? static_cast<float>(audio::held()) : static_cast<float>(audio::sine.sounding());
    if (strcmp(label, "silence") == 0) silent = r.meanUs();
    const float over = r.meanUs() - silent;
    v[0] = keys, v[1] = r.meanUs(), v[2] = r.block.worstUs, v[3] = r.load() * 100, v[4] = r.underruns;
    v[5] = audio::takeStats().pressWorstUs;
    v[6] = keys > 0 && over > 0 ? floorf(keys * (audio::BLOCK_US / 2.0f - silent) / over) : 0;
  };
  seedSteps[0] = {"silence", "off"};
  for (int k = 0; k < instruments::COUNT; ++k) {
    snprintf(seedCommands[k], sizeof(seedCommands[k]), "instrument %d; chord 8; wait 500", k);
    seedSteps[k + 1] = {instruments::NAMES[k], seedCommands[k]};
  }
  static constexpr const char* AFTER = "scan off; off";
  probe.plan({"notes", "the instrument playing, more and more keys held", "scan off; engine cells", AFTER, NOTE_STEPS, 10});
  probe.plan({"seeds", "every instrument, eight keys held (a kit: each of its drums)", "scan off; engine cells", AFTER, seedSteps, 1 + instruments::COUNT});
  probe.plan({"parts", "a bass, a pad, a lead and a kit, together", "scan off; engine cells", AFTER, PART_STEPS, 7});
  probe.plan({"sine", "the sine's voices, then every touch pin read beside them", "scan off; engine sine", AFTER, SINE_STEPS, 5});
  probe.attach();
}

// ============================================================================
void setup() {
  health.begin();
  loopHandle = xTaskGetCurrentTaskHandle();
  printing = xSemaphoreCreateMutex();
  injected = xQueueCreate(64, sizeof(mc::MidiMsg));
  sysexQueue = xQueueCreate(8, sizeof(SysExRequest));
  Serial.setTxBufferSize(2048);
  Serial.begin(115200);
  led.begin(board::LED, 1);
  button.begin(board::BUTTON);

  const int bad = controlTable.firstProblem();
  if (bad < 0) health.pass(mc::ota::CHECK_CONTROLS);
  else health.fail(mc::ota::CHECK_CONTROLS);
  songs::begin(slots::begin());  // (before the sound: formatting an empty partition stops it for seconds)
  if (!loader::begin()) mc::logPrintf("cells: no memory for the loader, no instrument can play");
  if (!processors::begin()) mc::logPrintf("processor: no memory for the planner, every key plays as it is");
  if (!hardwareTest.begin()) mc::logPrintf("test: no memory for the hardware test");
  loadState();
  int blamed[PARTS];
  loader::blamed(blamed);
  if (*std::max_element(blamed, blamed + PARTS) >= plays::PROGRAMS && whole) {
    mc::logPrintf("%s was chosen when the device crashed: not taken up again (choose it to try)", plays::called(whole).c_str());
    whole = 0;
  }
  for (const int b : blamed)
    for (int ch = 1; ch <= 16 && b >= 0; ++ch)
      if (channels.program(ch) == b) {
        mc::logPrintf("cells: %d %s was playing on channel %d when the device crashed: not taken up again (choose it to try)", b, slots::nameOf(b).c_str(), ch);
        channels.set(ch, ch == 1 ? 0 : AS_CHANNEL_1);
      }
  processors::blamed(blamed);
  for (const int slot : blamed)
    for (int ch = 1; ch <= 16; ++ch) {
      if (!slot || !channels.processor(ch) || processorSlot(ch, PROCESS_SEQUENCER, channels.pattern(ch)) != slot) continue;
      mc::logPrintf("processor: channel %d's was there when the device crashed: off now", ch);
      channels.setProcessor(ch, PROCESS_OFF);
    }
  mixParts();
  audio::output.setVolume(volume);
  audio::setGain(static_cast<Gain>(gain.load()));
  const bool sounding = audio::start();
  if (!sounding) mc::logPrintf("audio: %s", audio::i2s.error());

  usbMidi.begin("protocell", "microcell", 2, CABLE_NAMES);
  usbMidi.onSysEx(queueSysEx, nullptr);
  usbSerial.begin();
  protocol.setConfigPort(CONFIG_CABLE);
  updates.setVersion(PROTOCELL_VERSION);
  protocol.setExtension(&updates);
  protocol.addExtension(&setupSysEx);
  slots::player.measuring = [] { return probe.running() || hardwareTest.running(); };
  slots::player.partOf = [](int channel) { return partOf(channel); };
  slots::player.knob = [](int part, int k) {
    const mc::Control& c = controlTable.at(static_cast<uint16_t>(controlTable.indexOfNrpn(static_cast<uint16_t>(N_KNOB + k))));
    return mc::toWire(c, audio::parts[part].knob(k));
  };
  // (the one played on until another's turn comes, while one waits)
  slots::shelves.playedBy = [](int ch) {
    const uint16_t before = channels.partOf(ch) || ch == 1 ? processors::before(channels.partOf(ch)) : 0;
    return before ? before : processorSlot(ch, PROCESS_SEQUENCER, channels.pattern(ch));
  };
  protocol.setRoutes(&sensing::routes);
  protocol.setInputs(&sensing::inputs);
  sensing::detail::sink.setGliding = [](uint16_t nrpn, float v) {
    const int i = controlTable.indexOfNrpn(nrpn);
    if (i >= 0 && controlTable.at(static_cast<uint16_t>(i)).type == CtlType::Float) host.set(static_cast<uint16_t>(i), v);
  };
  protocol.addExtension(&slots::library);
  protocol.addExtension(&songs::files);
  if (!sensing::begin(console)) mc::logPrintf("pins: no memory to read them");
  clock::begin();
  xTaskCreatePinnedToCore(midiTask, "midi", 4096, nullptr, 10, &midiHandle, 0);

  addCommands();
  console.printf("%s: sound %s, %lu KB of internal RAM free, %lu KB of PSRAM; help lists what it does", PROTOCELL_VERSION,
                 sounding ? "on" : audio::i2s.error(), static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                 static_cast<unsigned long>(ESP.getPsramSize() / 1024));
  health.pass(mc::ota::CHECK_SETUP);
}

void loop() {
  health.step();
  mc::ota::serviceUpdates(updates, health);

  SysExRequest rq;
  while (xQueueReceive(sysexQueue, &rq, 0) == pdTRUE) {
    mc::UsbDeviceCable reply(usbMidi, rq.cable);
    // (the pins' task isn't kept waiting for more than a route set: a list only reads what this one writes)
    const bool edits = rq.len > 5 && (rq.data[4] == mc::proto::ROUTE_SET || rq.data[4] == mc::proto::ROUTES_DEFAULT) && sensing::routesLock;
    if (edits) xSemaphoreTake(sensing::routesLock, portMAX_DELAY);
    protocol.handleSysEx(rq.data, rq.len, reply, rq.cable);
    if (edits) xSemaphoreGive(sensing::routesLock);
  }
  slots::library.tick(millis());
  songs::files.tick(millis());
  serviceSongs(millis());

  while (Serial.available()) console.feed(Serial.read());
  while (usbSerial.available()) console.feed(usbSerial.read());

  probe.tick(millis());  // (its commands may wait)
  const uint32_t now = millis();
  testing = hardwareTest.running();
  // (a probe hears nothing it didn't play itself, and the hardware test reads the pins its own way)
  sensing::wanted = testing ? sensing::HELD : !probe.running() ? sensing::PLAYING : scanning ? sensing::QUIET : sensing::HELD;
  // (what the pins find as they are played is saved once nothing has sounded for two seconds: a flash write is heard)
  static uint32_t soundedAtMs = 0;
  if (audio::awake() || audio::sine.sounding()) soundedAtMs = now;
  if (now - soundedAtMs > 2000 && !probe.running() && !testing) slots::shelves.keep();
  if (sensing::learned && now - soundedAtMs > 2000 && !dirtyAtMs) sensing::learned = false, dirtyAtMs = (now - 2001) | 1;
  if (!probe.running()) measuredEngine = measuredInstrument = -1, measuredParts = false;
  for (mc::cells::Engine& e : audio::parts) e.most = probe.running() ? mc::cells::Engine::KEYS : keysAtOnce.load();
  if (const bool m = probe.running() || testing; m != measuring) {
    measuring = m;
    silence();  // (a key held on a processor would play on)
    audio::health.automatic = !m;  // (what is measured isn't thinned out meanwhile)
    if (m) audio::health.ask(-2);
    else plays::built = false;  // (a play's instruments made way for the probe's: its knobs are set again once they are back)
  }
  serviceRecorder();
  if (!measuring) serviceWhole();
  if (!loader::service(programOf, slots::find) && !measuring) serviceProcessors();
  if (!hardwareTest.running()) {  // (which sets both itself, and puts them back)
    static Gain applied = static_cast<Gain>(gain.load());
    const Gain want = static_cast<Gain>(gain.load());
    if (want != applied) audio::setGain(want), applied = want;
    audio::output.setVolume(volume);
  }
  if (const uint32_t at = dirtyAtMs; at && now - at > 2000 && !probe.running() && !hardwareTest.running()) {
    dirtyAtMs = 0;
    saveState();  // (a flash write stops both cores for its length: not while something is measured)
  }
  serviceButton(now, button.update(now));
  serviceLed(now);
  serviceUsb(now);
  delay(1);
}
