// fifth: the DAW-less brain on an M5Stack Tab5. Its first firmware is a hardware test: every part a
// brain needs (screen, touch, audio, sensors, power, SD, radio, both USB ports, the MIDI buses and
// the timing under load) checked one by one, on screen, with a report on the USB-C port's serial and
// UART0. It stays as fifth's hardware test mode once the brain's own firmware exists.
//
// Read before writing it: M5Stack's Tab5 page, M5Unified/M5GFX 0.3.1, arduino-esp32 4.0.0 and
// ESP-USB's host guide. Nothing here has run on a Tab5 yet; that is what it is for.

#include <Arduino.h>
#include <cstdlib>
#include <cstring>
#include <string>
#include <M5Unified.h>
#include <Preferences.h>
#include <SD.h>
#include <SD_MMC.h>
#include <SPI.h>
#include <USB.h>
#include <WiFi.h>
#include <esp_chip_info.h>
#include <esp_log.h>
#include <esp_timer.h>

#include "esp32-hal-hosted.h"
#include "hal/usb_serial_jtag_ll.h"
#include "soc/lp_system_struct.h"

#include <microcell/uart_midi.h>
#include <microcell/usb_device_midi.h>

#include "board_tab5.h"
#include "checks.h"
#include "tiny_host_probe.h"
#include "usb_host_probe.h"
#include <microcell/ota/tag.h>

using namespace fifth;

#ifndef FIFTH_VERSION
#define FIFTH_VERSION "0.0.7-spike" // a release sets it (docs/releases.md)
#endif

// What the flasher finds in its flash over serial (ota/tag.h); fifth takes no updates over SysEx yet.
MC_IMAGE_TAG("fifth");

// ---------------------------------------------------------------------------------------------------
// The checks

enum CheckId : uint8_t {
  C_CHIP, C_I2C, C_DISPLAY, C_TOUCH, C_SPEAKER, C_HEADPHONES, C_MIC, C_IMU, C_RTC, C_POWER,
  C_SD, C_WIFI, C_USB_HOST, C_USB_DEVICE, C_MIDI_IN, C_MIDI_OUT, C_TIMING, C_COUNT
};

static const CheckDecl CHECKS[C_COUNT] = {
    {"chip", "Chip and memory", "the P4's revision, PSRAM and flash, and that this image fits it", Verdict::Auto},
    {"i2c", "Internal I2C", "every part on the internal bus answers at its address", Verdict::Auto},
    {"display", "Display", "the panel shows colours, gradients and a sharp grid", Verdict::Yours},
    {"touch", "Touch", "touch points follow your fingers; two or more at once", Verdict::Auto},
    {"speaker", "Speaker", "the ES8388 and the amplifier play a tone on the speaker", Verdict::Yours},
    {"headphones", "Headphone jack", "the jack is detected and plays the tone", Verdict::Yours},
    {"mic", "Microphones", "the ES7210 hears you: clap near the top edge", Verdict::Auto},
    {"imu", "IMU", "the BMI270 reads one g at rest", Verdict::Auto},
    {"rtc", "Clock (RTC)", "the RX8130 keeps time", Verdict::Auto},
    {"power", "Power", "the INA226 reads the battery or the supply", Verdict::Auto},
    {"sd", "microSD", "a card mounts, a file is written and read back", Verdict::Auto},
    {"wifi", "Wi-Fi (ESP32-C6)", "the radio co-processor answers and scans", Verdict::Auto},
    {"usb_host", "USB-A host", "devices enumerate, through a hub too; MIDI is read", Verdict::Auto},
    {"usb_device", "USB-C MIDI device", "a computer sees 'fifth' and its Config port and sends to it", Verdict::Auto},
    {"midi_in", "MIDI in (UART)", "MIDI arrives on Port A (Unit MIDI) or the M5-Bus in", Verdict::Auto},
    {"midi_out", "MIDI out (UART)", "a note leaves on bus A, B and C", Verdict::Yours},
    {"timing", "Timing under load", "a 1 ms tick keeps time while the screen redraws", Verdict::Auto},
};

static CheckState states[C_COUNT];
static uint8_t selected = C_CHIP;
static bool listDirty = true;

// ---------------------------------------------------------------------------------------------------
// Hardware the checks share

static Preferences prefs;
static USBCDC usbSerial;
static mc::UsbDeviceMidi usbMidi;
// The USB-A host runs on one stack per boot, kept in prefs "host": 0 TinyUSB (the default),
// 1 ESP-USB high speed, 2 ESP-USB full-speed only
static constexpr uint8_t HOST_STACKS = 3;
static const char* const HOST_STACK_NAMES[HOST_STACKS] = {"TinyUSB", "ESP-USB HS", "ESP-USB FS-only"};
static UsbHostProbe espHost;
static TinyHostProbe tinyHost;
static HostProbe* usbHost = &tinyHost;
static uint8_t hostStack = 0;
static esp_err_t usbHostErr = ESP_OK;

static HardwareSerial uartA(1);  // Bus A: Port A, Unit MIDI (in and out)
static HardwareSerial uartB(2);  // Bus B out on G6, the M5-Bus MIDI in on G7
static HardwareSerial uartC(3);  // Bus C out on G52
static mc::UartMidiIn midiInA;
static mc::UartMidiIn midiInBus;
static bool portASwapped = false;
static uint32_t midiInCountA = 0, midiInCountBus = 0;
static mc::MidiMsg lastMidiIn;

static uint32_t usbDevIn = 0, usbDevOut = 0;

static JitterMeter jitter;
static esp_timer_handle_t tickTimer = nullptr;
static volatile int64_t nextPulseUs = 0;
static volatile int64_t pulseOffUs = 0;
static int64_t timingStartUs = 0;
static constexpr uint32_t PULSE_PERIOD_US = 20833;  // 24 ppqn at 120 bpm

static int16_t* micBuf = nullptr;
static constexpr size_t MIC_SAMPLES = 1024;
static float micPeak = 0;
static bool micStarted = false;
static bool speakerStarted = false;

static uint8_t touchMax = 0;
static uint16_t touchSize = 0;
static uint8_t displayPattern = 0;
static bool sdDone = false;
static bool wifiStarted = false;
static bool hpSeen[2] = {false, false};
static uint32_t rtcFirstSec = 0, rtcFirstMs = 0;

// ---------------------------------------------------------------------------------------------------
// Report

static bool showReport = false;

// ESP-IDF's log, kept on the screen too: the last LOG_LINES lines, for errors no terminal sees
static constexpr uint8_t LOG_LINES = 10;
static char logLines[LOG_LINES][112];
static volatile uint8_t logNext = 0;
static vprintf_like_t logPrevious = nullptr;

static int logTee(const char* fmt, va_list ap) {
  va_list copy;
  va_copy(copy, ap);
  char* l = logLines[logNext];
  vsnprintf(l, sizeof(logLines[0]), fmt, copy);
  va_end(copy);
  for (char* c = l; *c; ++c)
    if (*c == '\n' || *c == '\r' || *c == '\x1b') *c = ' ';
  logNext = (logNext + 1) % LOG_LINES;
  return logPrevious ? logPrevious(fmt, ap) : vprintf(fmt, ap);
}

static void printLine(const char* line) {
  Serial.println(line);
  if (usbSerial) usbSerial.println(line);
}

static void report(uint8_t id) {
  char line[200];
  reportLine(line, sizeof(line), CHECKS[id], states[id]);
  printLine(line);
}

static void reportAll() {
  char line[200];
  std::snprintf(line, sizeof(line), "fifth hardware test %s, board %s", FIFTH_VERSION,
                M5.getBoard() == m5::board_t::board_M5Tab5X ? "Tab5X" : "Tab5");
  printLine(line);
  for (uint8_t i = 0; i < C_COUNT; ++i) report(i);
  summaryLine(line, sizeof(line), tally(states, C_COUNT));
  printLine(line);
}

static void set(uint8_t id, Status s, const char* detail) {
  if (setStatus(states[id], s, detail, millis())) {
    listDirty = true;
    if (s != Status::Running) report(id);
  }
}

static void detail(uint8_t id, const char* fmt, ...) {
  char buf[96];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  if (states[id].status == Status::Untested) set(id, Status::Running, buf);
  else if (setDetail(states[id], buf)) listDirty = true;
}

// ---------------------------------------------------------------------------------------------------
// Probes run once at start

static void checkChip() {
  esp_chip_info_t info;
  esp_chip_info(&info);
  const uint32_t psramMb = ESP.getPsramSize() / (1024 * 1024);
  const uint32_t flashMb = ESP.getFlashChipSize() / (1024 * 1024);
#if CONFIG_ESP32P4_SELECTS_REV_LESS_V3
  const char* image = "image for v1.x";
#else
  const char* image = "image for v3.x";
#endif
  char d[96];
  std::snprintf(d, sizeof(d), "P4 v%u.%u, %u cores %lu MHz, PSRAM %lu MB, flash %lu MB, %s",
                info.revision / 100, info.revision % 100, info.cores,
                (unsigned long)getCpuFrequencyMhz(), (unsigned long)psramMb, (unsigned long)flashMb, image);
  const bool ok = psramMb >= 30 && flashMb >= 16;
  set(C_CHIP, ok ? Status::Pass : Status::Fail, d);
}

static void checkI2c() {
  char missing[80] = "";
  for (const auto& p : board::I2C_PARTS) {
    if (!M5.In_I2C.scanID(p.addr)) {
      std::strncat(missing, missing[0] ? ", " : "", sizeof(missing) - std::strlen(missing) - 1);
      std::strncat(missing, p.name, sizeof(missing) - std::strlen(missing) - 1);
    }
  }
  const bool gt911 = M5.In_I2C.scanID(board::TOUCH_ADDR_GT911);
  const bool st712x = M5.In_I2C.scanID(board::TOUCH_ADDR_ST712X);
  char d[96];
  if (missing[0]) {
    std::snprintf(d, sizeof(d), "missing: %s", missing);
    set(C_I2C, Status::Fail, d);
  } else {
    std::snprintf(d, sizeof(d), "all 7 parts; touch at %s", gt911 ? "0x14 (GT911)" : st712x ? "0x55 (ST712x)" : "none");
    set(C_I2C, (gt911 || st712x) ? Status::Pass : Status::Fail, d);
  }
}

// The card on the Tab5 sits on the P4's SDMMC slot 0 (IOMUX: CLK 43, CMD 44, D0-D3 39-42), whose pads
// are powered by the P4's on-chip LDO channel 4: Espressif's m5stack_tab5 BSP mounts it 4-bit at
// SDMMC_FREQ_HIGHSPEED with sd_pwr_ctrl_new_on_chip_ldo(.ldo_chan_id = 4) (esp-bsp
// bsp/m5stack_tab5/src/bsp_storage.c @ master, 2026-12-14; read). Arduino's SD_MMC defaults the P4 to
// SDR50 and, once a power channel is set, tries UHS-I's 1.8 V switch: a Tab5 run (2026-12-14) failed
// there with "failed to set clk". So the frequency is given. Tried in order until one mounts:
// 4-bit at 40 MHz, 4-bit at 20 MHz, 1-bit at 20 MHz (all with LDO 4), then SPI on the same pins as
// M5's Tab5 example has them (CS 42, SCK 43, MOSI 44, MISO 39, 25 MHz; docs.m5stack.com).
static SPIClass sdSpi(FSPI);
static fs::FS* sdFs = nullptr;
static const char* sdWay = "";

static bool mountSdmmc(bool oneBit, int khz, const char* way) {
  SD_MMC.end();
  SD_MMC.setPowerChannel(4);
  if (!SD_MMC.begin("/sdcard", oneBit, false, khz)) return false;
  sdFs = &SD_MMC;
  sdWay = way;
  return true;
}

static bool mountSd() {
  SD.end();
  if (mountSdmmc(false, SDMMC_FREQ_HIGHSPEED, "SDMMC 4-bit 40 MHz")) return true;
  if (mountSdmmc(false, SDMMC_FREQ_DEFAULT, "SDMMC 4-bit 20 MHz")) return true;
  if (mountSdmmc(true, SDMMC_FREQ_DEFAULT, "SDMMC 1-bit 20 MHz")) return true;
  SD_MMC.end();
  sdSpi.begin(43, 39, 44, 42);
  if (SD.begin(42, sdSpi, 25000000)) {
    sdFs = &SD;
    sdWay = "SPI 25 MHz";
    return true;
  }
  sdSpi.end();
  return false;
}

static void checkSd() {
  sdDone = true;
  if (!mountSd()) {
    set(C_SD, Status::Fail, "no card answers: SDMMC 4-bit 40/20 MHz, 1-bit, SPI tried (LDO 4); see the log");
    return;
  }
  fs::FS& fs = *sdFs;
  const uint64_t mb = (sdFs == &SD ? SD.cardSize() : SD_MMC.cardSize()) / (1024 * 1024);
  static uint8_t block[4096];
  for (size_t i = 0; i < sizeof(block); ++i) block[i] = static_cast<uint8_t>(i * 31 + 7);
  const uint32_t t0 = micros();
  File f = fs.open("/fifth-test.bin", FILE_WRITE);
  bool ok = f;
  for (int i = 0; ok && i < 64; ++i) ok = f.write(block, sizeof(block)) == sizeof(block);
  if (f) f.close();
  const uint32_t tw = micros() - t0;
  const uint32_t t1 = micros();
  f = fs.open("/fifth-test.bin", FILE_READ);
  static uint8_t back[4096];
  for (int i = 0; ok && i < 64; ++i) ok = f.read(back, sizeof(back)) == sizeof(back) && memcmp(back, block, sizeof(block)) == 0;
  if (f) f.close();
  const uint32_t tr = micros() - t1;
  fs.remove("/fifth-test.bin");
  char d[96];
  std::snprintf(d, sizeof(d), "%s, %llu MB; 256 KB written %lu KB/s, read %lu KB/s%s", sdWay,
                (unsigned long long)mb, (unsigned long)(256000000ULL / (tw ? tw : 1)),
                (unsigned long)(256000000ULL / (tr ? tr : 1)), ok ? "" : ", MISMATCH");
  set(C_SD, ok ? Status::Pass : Status::Fail, d);
}

// ---------------------------------------------------------------------------------------------------
// Probes that run all the time

static void startUsbHost() {
  hostStack = prefs.getUChar("host", 0) % HOST_STACKS;
  M5.Power.setExtOutput(true, m5::ext_port_mask_t::ext_USB);  // 5 V on the USB-A socket
  if (hostStack == 0) {
    usbHost = &tinyHost;
    usbHostErr = tinyHost.begin();
  } else {
    usbHost = &espHost;
    usbHostErr = espHost.begin(hostStack == 2);
  }
  if (usbHostErr != ESP_OK) {
    char d[96];
    std::snprintf(d, sizeof(d), "host did not install: %s", esp_err_to_name(usbHostErr));
    set(C_USB_HOST, Status::Fail, d);
  } else {
    detail(C_USB_HOST, "%s host up; plug a controller or a hub", usbHost->modeWord());
  }
}

static void pollUsbHost() {
  if (!usbHost->isInstalled()) return;
  const uint8_t n = usbHost->deviceCount();
  char d[96];
  std::snprintf(d, sizeof(d), "%s: %u device%s, %u MIDI, %lu messages", usbHost->modeWord(),
                n, n == 1 ? "" : "s", usbHost->midiCount(), (unsigned long)usbHost->midiMessages());
  if (n == 0) {
    char port[40];
    HostProbe::portLine(port, sizeof(port));
    std::snprintf(d, sizeof(d), "%s: none; %lu new; port %s", usbHost->modeWord(), (unsigned long)usbHost->newDevents(), port);
  }
  if (n > 0 && states[C_USB_HOST].status != Status::Pass && states[C_USB_HOST].status != Status::Skipped)
    set(C_USB_HOST, Status::Pass, d);
  else
    detail(C_USB_HOST, "%s", d);
}

static bool usbStarted = false;

static void pollUsbDevice() {
  mc::MidiMsg m;
  while (usbMidi.poll(m)) {
    ++usbDevIn;
    // echo what arrives back on the cable it came on, so the computer sees the round trip
    usbMidi.setTxCable(m.port);
    const uint8_t n = m.byteLength();
    if (n) {
      const uint8_t b[3] = {m.status, m.data1, m.data2};
      usbMidi.writeRaw(b, n);
      ++usbDevOut;
    }
  }
  const bool mounted = tud_mounted();
  const bool terminal = usbSerial;
  // which way the two full-speed PHYs point: 1 = FS OTG on PHY0 (G24/25, the USB-C socket)
  const unsigned phySel = LP_SYS.usb_ctrl.sw_usb_phy_sel;
  char d[96];
  if (mounted)
    std::snprintf(d, sizeof(d), "mounted%s; %lu in, %lu echoed; terminal %s", tud_suspended() ? " (suspended)" : "",
                  (unsigned long)usbDevIn, (unsigned long)usbDevOut, terminal ? "open" : "closed");
  else
    std::snprintf(d, sizeof(d), "not mounted: %s; USB %s, PHY sel %u", tud_connected() ? "attached, no config" : "no host seen",
                  usbStarted ? "started" : "DID NOT START", phySel);
  // the computer enumerated it and either sent MIDI or opened the terminal: both ways round work
  if (mounted && (usbDevIn > 0 || terminal) && states[C_USB_DEVICE].status == Status::Running)
    set(C_USB_DEVICE, Status::Pass, d);
  else
    detail(C_USB_DEVICE, "%s", d);
}

static void beginPortA() {
  midiInA.begin(uartA, portASwapped ? board::BUS_A_TX : board::BUS_A_RX,
                portASwapped ? board::BUS_A_RX : board::BUS_A_TX);
}

static void pollMidiIn() {
  mc::MidiMsg m;
  while (midiInA.poll(m)) {
    if (m.isRealtime()) continue;
    ++midiInCountA;
    lastMidiIn = m;
  }
  while (midiInBus.poll(m)) {
    if (m.isRealtime()) continue;
    ++midiInCountBus;
    lastMidiIn = m;
  }
  char d[96];
  std::snprintf(d, sizeof(d), "Port A (RX G%d) %lu, M5-Bus G7 %lu; last %02X %02X %02X",
                portASwapped ? board::BUS_A_TX : board::BUS_A_RX, (unsigned long)midiInCountA,
                (unsigned long)midiInCountBus, lastMidiIn.status, lastMidiIn.data1, lastMidiIn.data2);
  if ((midiInCountA || midiInCountBus) && states[C_MIDI_IN].status == Status::Running)
    set(C_MIDI_IN, Status::Pass, d);
  else
    detail(C_MIDI_IN, "%s", d);
}

static void sendTestNote() {
  static const uint8_t on[3] = {0x90, 60, 100};
  static const uint8_t off[3] = {0x80, 60, 0};
  for (HardwareSerial* u : {&uartA, &uartB, &uartC}) u->write(on, 3);
  delay(250);
  for (HardwareSerial* u : {&uartA, &uartB, &uartC}) u->write(off, 3);
  detail(C_MIDI_OUT, "C4 sent on A (G%d), B (G6) and C (G52); did your gear play it?",
         portASwapped ? board::BUS_A_RX : board::BUS_A_TX);
}

// Runs in the esp_timer task every millisecond: the stand-in for a brain's clock.
static void onTick(void*) {
  const int64_t now = esp_timer_get_time();
  jitter.tick(now);
  if (now >= nextPulseUs) {
    digitalWrite(board::SYNC_OUT, HIGH);
    pulseOffUs = now + 5000;
    nextPulseUs += PULSE_PERIOD_US;
  } else if (pulseOffUs && now >= pulseOffUs) {
    digitalWrite(board::SYNC_OUT, LOW);
    pulseOffUs = 0;
  }
}

static void restartTiming() {
  jitter.reset(1000);
  timingStartUs = esp_timer_get_time();
  nextPulseUs = timingStartUs;
}

static void pollTiming() {
  const uint32_t secs = static_cast<uint32_t>((esp_timer_get_time() - timingStartUs) / 1000000);
  char d[96];
  std::snprintf(d, sizeof(d), "worst %lu us, mean %lu us over %lu s; 24 ppqn pulses on G16",
                (unsigned long)jitter.worstUs(), (unsigned long)jitter.meanUs(), (unsigned long)secs);
  if (selected == C_TIMING && secs >= 10 && states[C_TIMING].status == Status::Running) {
    // a 24 ppqn tick at 300 bpm is 8.3 ms: 500 us late is 6 % of it, 2 ms a quarter, which a
    // listener hears as a loose clock
    set(C_TIMING, jitter.worstUs() < 500 ? Status::Pass : Status::Fail, d);
  } else {
    detail(C_TIMING, "%s%s", d, selected == C_TIMING ? "" : " (open this check to load the screen)");
  }
}

// __DATE__ ("Dec 14 2026") and __TIME__ ("15:04:05") as the RTC's date and time
static m5::rtc_datetime_t buildTime() {
  static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
  m5::rtc_datetime_t dt;
  const char* date = __DATE__;
  const char* time = __TIME__;
  dt.date.month = static_cast<int8_t>((std::strstr(months, std::string(date, 3).c_str()) - months) / 3 + 1);
  dt.date.date = static_cast<int8_t>(std::atoi(date + 4));
  dt.date.year = static_cast<int16_t>(std::atoi(date + 7));
  dt.time.hours = static_cast<int8_t>(std::atoi(time));
  dt.time.minutes = static_cast<int8_t>(std::atoi(time + 3));
  dt.time.seconds = static_cast<int8_t>(std::atoi(time + 6));
  // Zeller's rule, Sunday = 0, as the RX8130's weekday bit wants it
  int y = dt.date.year, m = dt.date.month;
  if (m < 3) { m += 12; --y; }
  const int h = (dt.date.date + 13 * (m + 1) / 5 + y + y / 4 - y / 100 + y / 400) % 7;
  dt.date.weekDay = static_cast<int8_t>((h + 6) % 7);
  return dt;
}

static uint8_t toBcd(int v) { return static_cast<uint8_t>(((v / 10) << 4) | (v % 10)); }

// RX8130 0x10-0x16: seconds, minutes, hours, weekday (one bit), day, month, year (BCD)
static bool writeRtcByRegister(const m5::rtc_datetime_t& dt) {
  const uint8_t v[7] = {toBcd(dt.time.seconds), toBcd(dt.time.minutes),   toBcd(dt.time.hours),
                        static_cast<uint8_t>(1u << (dt.date.weekDay & 7)), toBcd(dt.date.date),
                        toBcd(dt.date.month),   toBcd(dt.date.year % 100)};
  bool ok = true;
  for (uint8_t i = 0; i < 7; ++i) ok &= M5.In_I2C.writeRegister8(board::ADDR_RX8130, 0x10 + i, v[i], 400000);
  return ok;
}

static void pollSensors() {
  float ax = 0, ay = 0, az = 0;
  if (M5.Imu.isEnabled() && M5.Imu.update() && M5.Imu.getAccel(&ax, &ay, &az)) {
    const float g = sqrtf(ax * ax + ay * ay + az * az);
    char d[96];
    std::snprintf(d, sizeof(d), "%.2f g (x %.2f, y %.2f, z %.2f)", g, ax, ay, az);
    if (g > 0.85f && g < 1.15f && states[C_IMU].status != Status::Pass) set(C_IMU, Status::Pass, d);
    else detail(C_IMU, "%s", d);
  } else if (states[C_IMU].status == Status::Untested) {
    set(C_IMU, Status::Fail, "no IMU found");
  }

  if (M5.Rtc.isEnabled()) {
    m5::rtc_datetime_t dt;
    static uint32_t rtcBadSinceMs = 0;
    static bool rtcWasSet = false;
    if (!M5.Rtc.getDateTime(&dt)) {
      // An RX8130 that lost its backup holds no valid date (the weekday register is 0), and M5Unified
      // refuses to read it. Its own clock: set it to the build time once and see it run.
      static bool rtcSetOk = false;
      if (!rtcBadSinceMs) rtcBadSinceMs = millis();
      if (!rtcWasSet && millis() - rtcBadSinceMs > 1000) {
        rtcWasSet = true;
        rtcSetOk = M5.Rtc.setDateTime(buildTime());
        // The second run (2026-12-14) saw M5Unified's 7-byte write refused while single-register writes
        // to the same chip work, and the day register holding 00: write the seven registers one by one.
        if (!rtcSetOk) rtcSetOk = writeRtcByRegister(buildTime());
        // the flag register (0x1D) is write-0-to-clear: 0xFD clears VLF (bit 1, "voltage was low,
        // time lost") alone (Epson RX8130CE application manual; read, not run)
        M5.In_I2C.writeRegister8(board::ADDR_RX8130, 0x1D, 0xFD, 400000);
        detail(C_RTC, "held no valid time; set to the build time");
      } else if (rtcWasSet && millis() - rtcBadSinceMs > 5000) {
        // what it holds, for the next step: time and date (0x10-0x16), flag, control 0 and 1
        uint8_t r[7] = {};
        M5.In_I2C.readRegister(board::ADDR_RX8130, 0x10, r, sizeof(r), 400000);
        const uint8_t f = M5.In_I2C.readRegister8(board::ADDR_RX8130, 0x1D, 400000);
        const uint8_t c0 = M5.In_I2C.readRegister8(board::ADDR_RX8130, 0x1E, 400000);
        const uint8_t c1 = M5.In_I2C.readRegister8(board::ADDR_RX8130, 0x1F, 400000);
        char d[96];
        std::snprintf(d, sizeof(d), "no valid time; set %s; 10-16 %02x %02x %02x %02x %02x %02x %02x; 1D-1F %02x %02x %02x",
                      rtcSetOk ? "ok" : "refused both ways", r[0], r[1], r[2], r[3], r[4], r[5], r[6], f, c0, c1);
        set(C_RTC, Status::Fail, d);
      } else {
        detail(C_RTC, "answers, but holds no valid time");
      }
    } else {
      const uint32_t s = dt.time.hours * 3600 + dt.time.minutes * 60 + dt.time.seconds;
      if (!rtcFirstMs) {
        rtcFirstSec = s;
        rtcFirstMs = millis();
      }
      char d[96];
      std::snprintf(d, sizeof(d), "%04d-%02d-%02d %02d:%02d:%02d%s%s", dt.date.year, dt.date.month, dt.date.date,
                    dt.time.hours, dt.time.minutes, dt.time.seconds, dt.date.year < 2025 ? " (not set yet)" : "",
                    rtcWasSet ? " (set to the build time)" : "");
      if (millis() - rtcFirstMs > 3000 && s != rtcFirstSec && states[C_RTC].status != Status::Pass)
        set(C_RTC, Status::Pass, d);
      else if (millis() - rtcFirstMs > 6000 && s == rtcFirstSec)
        set(C_RTC, Status::Fail, "time does not advance");
      else
        detail(C_RTC, "%s", d);
    }
  } else if (states[C_RTC].status == Status::Untested) {
    set(C_RTC, Status::Fail, "no RTC found");
  }

  const int16_t vb = M5.Power.getBatteryVoltage();
  const int32_t ib = M5.Power.getBatteryCurrent();
  const int16_t vbus = M5.Power.getVBUSVoltage();
  char d[96];
  std::snprintf(d, sizeof(d), "battery %d mV %ld mA, %ld%%%s; VBUS %d mV", vb, (long)ib,
                (long)M5.Power.getBatteryLevel(), M5.Power.isCharging() ? " charging" : "", vbus);
  if ((vb > 3000 || vbus > 3000) && states[C_POWER].status != Status::Pass) set(C_POWER, Status::Pass, d);
  else detail(C_POWER, "%s", d);

  const bool hp = M5.getIOExpander(0).digitalRead(board::IOE1_HP_DETECT);
  hpSeen[hp ? 1 : 0] = true;
}

static void pollWifi() {
  if (!wifiStarted) return;
  const int16_t n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;
  uint32_t hM = 0, hm = 0, hp = 0, sM = 0, sm = 0, sp = 0;
  hostedGetHostVersion(&hM, &hm, &hp);
  hostedGetSlaveVersion(&sM, &sm, &sp);
  char d[96];
  if (n == WIFI_SCAN_FAILED) {
    std::snprintf(d, sizeof(d), "scan failed; C6 fw %lu.%lu.%lu, host %lu.%lu.%lu", (unsigned long)sM,
                  (unsigned long)sm, (unsigned long)sp, (unsigned long)hM, (unsigned long)hm, (unsigned long)hp);
    set(C_WIFI, Status::Fail, d);
  } else {
    int best = -127;
    for (int i = 0; i < n; ++i) best = max(best, (int)WiFi.RSSI(i));
    std::snprintf(d, sizeof(d), "%d networks, best %d dBm; C6 fw %lu.%lu.%lu%s", n, n ? best : 0, (unsigned long)sM,
                  (unsigned long)sm, (unsigned long)sp, hostedHasUpdate() ? " (older than host)" : "");
    set(C_WIFI, Status::Pass, d);
  }
  WiFi.scanDelete();
  wifiStarted = false;
}

static void startWifiScan() {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  if (WiFi.scanNetworks(true) == WIFI_SCAN_FAILED) {
    set(C_WIFI, Status::Fail, "the radio did not start (ESP-Hosted link to the C6)");
    return;
  }
  wifiStarted = true;
  detail(C_WIFI, "scanning...");
}

// ---------------------------------------------------------------------------------------------------
// Audio: the speaker and the mics share one I2S port, so only one runs at a time

// What the speaker path holds, for a silent speaker: whether the I2S started, the ES8388's chip
// power (reg 2, 0x0A up), DAC power (4, 0x3C) and mute (25, 0x20 unmuted), the amplifier's enable
// (PI4IO 0x43 output register 0x05 bit 1) and whether USB Serial/JTAG still holds G26/27.
static void audioDiag(uint8_t id) {
  const uint8_t r2 = M5.In_I2C.readRegister8(board::ADDR_ES8388, 2, 400000);
  const uint8_t r4 = M5.In_I2C.readRegister8(board::ADDR_ES8388, 4, 400000);
  const uint8_t r25 = M5.In_I2C.readRegister8(board::ADDR_ES8388, 25, 400000);
  const uint8_t amp = M5.In_I2C.readRegister8(board::ADDR_PI4IO_1, 0x05, 400000);
  detail(id, "I2S %s; ES8388 r2 %02x r4 %02x r25 %02x; amp %s; USJ pads %s", speakerStarted ? "up" : "DID NOT START",
         r2, r4, r25, (amp & 0x02) ? "on" : "off", usb_serial_jtag_ll_phy_is_pad_enabled() ? "ON" : "off");
}

static void audioFor(uint8_t id) {
  const bool wantSpeaker = id == C_SPEAKER || id == C_HEADPHONES;
  const bool wantMic = id == C_MIC;
  if (!wantSpeaker && speakerStarted) {
    M5.Speaker.end();
    speakerStarted = false;
  }
  if (!wantMic && micStarted) {
    M5.Mic.end();
    micStarted = false;
  }
  if (wantSpeaker && !speakerStarted) {
    speakerStarted = M5.Speaker.begin();
    M5.Speaker.setVolume(160);
    audioDiag(id);
  }
  if (wantMic && !micStarted) {
    micStarted = M5.Mic.begin();
    micPeak = 0;
  }
}

static void playTone() {
  if (!speakerStarted) return;
  M5.Speaker.tone(440, 300);
  delay(320);
  M5.Speaker.tone(660, 300);
  audioDiag(selected);
}

static void pollMic() {
  if (!micStarted || !micBuf) return;
  if (M5.Mic.isRecording()) return;
  int32_t peak = 0;
  for (size_t i = 0; i < MIC_SAMPLES; ++i) peak = max(peak, (int32_t)abs(micBuf[i]));
  micPeak = micPeak * 0.8f + (peak / 32768.0f) * 0.2f;
  if (peak > 16000 && states[C_MIC].status != Status::Pass) {
    char d[96];
    std::snprintf(d, sizeof(d), "heard a peak of %ld / 32767", (long)peak);
    set(C_MIC, Status::Pass, d);
  } else {
    char bar[16];
    levelBar(bar, sizeof(bar), micPeak * 4, 10);
    detail(C_MIC, "level %s", bar);
  }
  M5.Mic.record(micBuf, MIC_SAMPLES, 16000);
}

// ---------------------------------------------------------------------------------------------------
// The screen: the list of checks on the left, the open check on the right, its buttons below it

static uint16_t col(uint32_t rgb) {
  return lgfx::color565((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
}
namespace pal {
static const uint16_t BG = col(0x080810), SURFACE = col(0x101418), BORDER = col(0x282C30),
                      TEXT = col(0xEEEEEE), MUTED = col(0x8A93A0), GREEN = col(0x2EC27E),
                      RED = col(0xE5484D), AMBER = col(0xF5A524), CYAN = col(0x00C8F0), DIM = col(0x3A3F48);
}  // namespace pal

static constexpr int W = 1280, H = 720;
static constexpr int HEAD_H = 56, LIST_W = 440, ROW_H = 36, LIST_Y = 64, REPORT_W = 160;
static constexpr int PANEL_X = 456, PANEL_Y = 64, PANEL_W = W - PANEL_X - 8, PANEL_H = 560;
static constexpr int BTN_Y = 640, BTN_H = 72, BTN_W = 190, BTN_GAP = 12;

static M5Canvas panel(&M5.Display);

enum Button : uint8_t { B_PASS, B_FAIL, B_SKIP, B_ACTION, B_COUNT };

static uint16_t statusColour(Status s) {
  switch (s) {
    case Status::Pass: return pal::GREEN;
    case Status::Fail: return pal::RED;
    case Status::Running: return pal::AMBER;
    case Status::Skipped: return pal::MUTED;
    default: return pal::DIM;
  }
}

static const char* actionLabel(uint8_t id) {
  switch (id) {
    case C_DISPLAY: return "Next pattern";
    case C_SPEAKER:
    case C_HEADPHONES: return "Play tone";
    case C_SD: return "Test again";
    case C_WIFI: return "Scan";
    case C_USB_HOST: {
      static char label[32];
      std::snprintf(label, sizeof(label), "Try %s", HOST_STACK_NAMES[(hostStack + 1) % HOST_STACKS]);
      return label;
    }
    case C_MIDI_IN: return "Swap Port A";
    case C_MIDI_OUT: return "Send note";
    case C_TIMING: return "Restart";
    case C_I2C: return "Scan again";
    default: return nullptr;
  }
}

static void drawHeader() {
  auto& d = M5.Display;
  d.fillRect(0, 0, W, HEAD_H, pal::SURFACE);
  d.setFont(&fonts::DejaVu24);
  d.setTextColor(pal::TEXT, pal::SURFACE);
  d.setTextDatum(middle_left);
  d.drawString("fifth  hardware test", 16, HEAD_H / 2);
  const Tally t = tally(states, C_COUNT);
  char s[96];
  std::snprintf(s, sizeof(s), "%u pass  %u fail  %u skipped  %u open", t.pass, t.fail, t.skipped, t.open);
  d.setFont(&fonts::DejaVu18);
  d.setTextDatum(middle_right);
  d.drawString(s, W - REPORT_W - 32, HEAD_H / 2);
  d.fillRoundRect(W - REPORT_W - 8, 8, REPORT_W, HEAD_H - 16, 8, showReport ? pal::BORDER : pal::BG);
  d.setTextDatum(middle_center);
  d.setTextColor(pal::TEXT, showReport ? pal::BORDER : pal::BG);
  d.drawString("Report", W - REPORT_W / 2 - 8, HEAD_H / 2);
}

static void drawList() {
  auto& d = M5.Display;
  d.setFont(&fonts::DejaVu18);
  for (uint8_t i = 0; i < C_COUNT; ++i) {
    const int y = LIST_Y + i * ROW_H;
    const bool sel = i == selected;
    const uint16_t bg = sel ? pal::BORDER : pal::BG;
    d.fillRect(0, y, LIST_W, ROW_H - 2, bg);
    d.fillRoundRect(12, y + 9, 16, 16, 4, statusColour(states[i].status));
    d.setTextColor(pal::TEXT, bg);
    d.setTextDatum(middle_left);
    d.drawString(CHECKS[i].label, 40, y + ROW_H / 2);
    d.setTextColor(statusColour(states[i].status), bg);
    d.setTextDatum(middle_right);
    d.drawString(statusWord(states[i].status), LIST_W - 12, y + ROW_H / 2);
  }
}

static void drawButtons() {
  auto& d = M5.Display;
  d.fillRect(PANEL_X, BTN_Y, PANEL_W, BTN_H, pal::BG);
  d.setFont(&fonts::DejaVu24);
  d.setTextDatum(middle_center);
  const bool yours = CHECKS[selected].verdict == Verdict::Yours;
  const char* labels[B_COUNT] = {yours ? "Pass" : nullptr, yours ? "Fail" : nullptr, "Skip", actionLabel(selected)};
  const uint16_t fills[B_COUNT] = {pal::GREEN, pal::RED, pal::DIM, pal::CYAN};
  for (uint8_t b = 0; b < B_COUNT; ++b) {
    if (!labels[b]) continue;
    const int x = PANEL_X + b * (BTN_W + BTN_GAP);
    d.fillRoundRect(x, BTN_Y, BTN_W, BTN_H, 10, fills[b]);
    d.setTextColor(pal::BG, fills[b]);
    d.drawString(labels[b], x + BTN_W / 2, BTN_Y + BTN_H / 2);
  }
}

static void drawPanelText(const char* title, const char* what) {
  panel.fillScreen(pal::SURFACE);
  panel.setFont(&fonts::DejaVu40);
  panel.setTextColor(pal::TEXT, pal::SURFACE);
  panel.setTextDatum(top_left);
  panel.drawString(title, 24, 20);
  panel.setFont(&fonts::DejaVu18);
  panel.setTextColor(pal::MUTED, pal::SURFACE);
  panel.drawString(what, 24, 76);
  panel.setFont(&fonts::DejaVu24);
  panel.setTextColor(statusColour(states[selected].status), pal::SURFACE);
  panel.drawString(statusWord(states[selected].status), 24, 116);
  panel.setTextColor(pal::TEXT, pal::SURFACE);
  panel.drawString(states[selected].detail, 24, 152);
}

static void drawDisplayPattern() {
  const int top = 200, h = PANEL_H - top - 16, w = PANEL_W - 48;
  switch (displayPattern % 3) {
    case 0: {
      static const uint32_t bars[] = {0xFFFFFF, 0xFFFF00, 0x00FFFF, 0x00FF00, 0xFF00FF, 0xFF0000, 0x0000FF, 0x000000};
      for (int i = 0; i < 8; ++i) panel.fillRect(24 + i * w / 8, top, w / 8 + 1, h, col(bars[i]));
      break;
    }
    case 1:
      for (int x = 0; x < w; ++x) {
        const uint8_t v = static_cast<uint8_t>(x * 255 / (w - 1));
        panel.drawFastVLine(24 + x, top, h / 4, lgfx::color565(v, 0, 0));
        panel.drawFastVLine(24 + x, top + h / 4, h / 4, lgfx::color565(0, v, 0));
        panel.drawFastVLine(24 + x, top + h / 2, h / 4, lgfx::color565(0, 0, v));
        panel.drawFastVLine(24 + x, top + 3 * h / 4, h / 4, lgfx::color565(v, v, v));
      }
      break;
    default:
      panel.fillRect(24, top, w, h, pal::BG);
      for (int x = 0; x <= w; x += 20) panel.drawFastVLine(24 + x, top, h, x % 100 ? pal::DIM : pal::TEXT);
      for (int y = 0; y <= h; y += 20) panel.drawFastHLine(24, top + y, w, y % 100 ? pal::DIM : pal::TEXT);
      break;
  }
}

static void drawTouchView() {
  const int top = 200;
  panel.fillRect(24, top, PANEL_W - 48, PANEL_H - top - 16, pal::BG);
  panel.setFont(&fonts::DejaVu18);
  panel.setTextColor(pal::MUTED, pal::BG);
  panel.drawString("touch anywhere, with several fingers", 40, top + 16);
  const uint8_t n = M5.Touch.getCount();
  for (uint8_t i = 0; i < n; ++i) {
    const auto& t = M5.Touch.getDetail(i);
    const int x = t.x - PANEL_X, y = t.y - PANEL_Y;
    panel.fillCircle(x, y, 28, pal::CYAN);
    panel.setTextColor(pal::BG, pal::CYAN);
    panel.setTextDatum(middle_center);
    char s[8];
    std::snprintf(s, sizeof(s), "%u", t.id);
    panel.drawString(s, x, y);
    panel.setTextDatum(top_left);
  }
}

// the last errors ESP-IDF logged (this build keeps errors only)
static void drawLog(int y) {
  panel.setFont(&fonts::DejaVu12);
  panel.setTextColor(pal::MUTED, pal::SURFACE);
  panel.drawString("log:", 24, y);
  for (uint8_t i = 0; i < LOG_LINES; ++i) {
    const char* l = logLines[(logNext + i) % LOG_LINES];
    if (l[0]) panel.drawString(l, 24, y += 20);
  }
}

static void drawUsbHostView() {
  panel.setFont(&fonts::DejaVu18);
  panel.setTextColor(pal::TEXT, pal::SURFACE);
  int y = 200;
  for (uint8_t i = 0; i < usbHost->maxDevices(); ++i) {
    if (!usbHost->present(i)) continue;
    char s[96];
    usbHost->line(i, s, sizeof(s));
    char tail[40];
    usbHost->midiTail(i, tail, sizeof(tail));
    panel.drawString(s, 24, y);
    panel.setTextColor(pal::CYAN, pal::SURFACE);
    panel.drawString(tail, 24, y + 24);
    panel.setTextColor(pal::TEXT, pal::SURFACE);
    y += 56;
  }
  if (y == 200) {
    panel.setTextColor(pal::MUTED, pal::SURFACE);
    panel.drawString("no device yet: plug a MIDI controller, then the same through a hub", 24, y);
    char s[64];
    HostProbe::irqLine(s, sizeof(s));
    panel.setTextColor(pal::TEXT, pal::SURFACE);
    panel.drawString(s, 24, y + 32);
    y += 72;
  }
  {
    char c[80];
    usbHost->countsLine(c, sizeof(c));
    if (c[0]) {
      panel.setFont(&fonts::DejaVu18);
      panel.setTextColor(pal::MUTED, pal::SURFACE);
      panel.drawString(c, 24, y);
      y += 32;
    }
  }
  drawLog(y);
}

static void drawTimingLoad(uint32_t nowMs) {
  // a full redraw every frame: the load the tick has to survive
  const int top = 200, h = PANEL_H - top - 16, w = PANEL_W - 48;
  for (int i = 0; i < 32; ++i) {
    const int x = 24 + ((nowMs / 4 + i * 37) % w);
    panel.fillRect(24 + i * w / 32, top, w / 32, h, (i + nowMs / 100) % 2 ? pal::DIM : pal::BG);
    panel.drawFastVLine(x, top, h, pal::CYAN);
  }
}

// The report as it went out, on the screen too: it needs neither a terminal nor a cable.
static void drawReport() {
  panel.fillScreen(pal::SURFACE);
  panel.setFont(&fonts::DejaVu24);
  panel.setTextColor(pal::TEXT, pal::SURFACE);
  panel.setTextDatum(top_left);
  panel.drawString("Report", 24, 16);
  panel.setFont(&fonts::DejaVu12);
  panel.setTextColor(pal::MUTED, pal::SURFACE);
  char line[200];
  std::snprintf(line, sizeof(line), "also sent to UART0 (M5-Bus G37) and to the USB-C terminal (%s); tap a check to go back",
                usbSerial ? "open" : "not open");
  panel.drawString(line, 24, 50);
  panel.setTextColor(pal::TEXT, pal::SURFACE);
  int y = 80;
  for (uint8_t i = 0; i < C_COUNT; ++i, y += 24) {
    reportLine(line, sizeof(line), CHECKS[i], states[i]);
    panel.setTextColor(statusColour(states[i].status), pal::SURFACE);
    panel.drawString(line, 24, y);
  }
  summaryLine(line, sizeof(line), tally(states, C_COUNT));
  panel.setTextColor(pal::TEXT, pal::SURFACE);
  panel.drawString(line, 24, y + 8);
}

static void drawPanel(uint32_t nowMs) {
  if (showReport) {
    drawReport();
    panel.pushSprite(PANEL_X, PANEL_Y);
    return;
  }
  drawPanelText(CHECKS[selected].label, CHECKS[selected].what);
  switch (selected) {
    case C_DISPLAY: drawDisplayPattern(); break;
    case C_TOUCH: drawTouchView(); break;
    case C_USB_HOST: drawUsbHostView(); break;
    case C_SD: drawLog(200); break;
    case C_TIMING: drawTimingLoad(nowMs); break;
    case C_HEADPHONES: {
      panel.setFont(&fonts::DejaVu24);
      panel.setTextColor(pal::TEXT, pal::SURFACE);
      const bool hp = M5.getIOExpander(0).digitalRead(board::IOE1_HP_DETECT);
      char s[80];
      std::snprintf(s, sizeof(s), "jack detect now: %s (seen %s%s)", hp ? "high" : "low", hpSeen[0] ? "low " : "",
                    hpSeen[1] ? "high" : "");
      panel.drawString(s, 24, 220);
      panel.drawString("plug and unplug headphones, then play the tone", 24, 260);
      break;
    }
    case C_MIC: {
      const int w = PANEL_W - 48;
      panel.fillRect(24, 220, w, 40, pal::BG);
      panel.fillRect(24, 220, static_cast<int>(w * min(1.0f, micPeak * 4)), 40, pal::GREEN);
      break;
    }
    default: break;
  }
  panel.pushSprite(PANEL_X, PANEL_Y);
}

static void openCheck(uint8_t id) {
  selected = id;
  audioFor(id);
  if (states[id].status == Status::Untested) set(id, Status::Running, "");
  if (id == C_TIMING) restartTiming();
  if (id == C_WIFI && !wifiStarted && states[id].status != Status::Pass) startWifiScan();
  listDirty = true;
  drawButtons();
}

static void action(uint8_t id) {
  switch (id) {
    case C_DISPLAY: ++displayPattern; break;
    case C_SPEAKER:
    case C_HEADPHONES: playTone(); break;
    case C_SD: checkSd(); break;
    case C_WIFI: startWifiScan(); break;
    case C_USB_HOST:
      prefs.putUChar("host", (hostStack + 1) % HOST_STACKS);
      printLine("fifth usb_host restarting to switch host stack");
      delay(200);
      ESP.restart();
      break;
    case C_MIDI_IN: portASwapped = !portASwapped; beginPortA(); break;
    case C_MIDI_OUT: sendTestNote(); break;
    case C_TIMING: restartTiming(); set(C_TIMING, Status::Running, nullptr); break;
    case C_I2C: checkI2c(); break;
    default: break;
  }
}

static void handleTouch() {
  if (M5.Touch.getCount() == 0) return;
  const auto& t = M5.Touch.getDetail(0);
  if (selected == C_TOUCH) {
    const uint8_t n = M5.Touch.getCount();
    if (n > touchMax) touchMax = n;
    if (t.size) touchSize = t.size;
    char d[96];
    std::snprintf(d, sizeof(d), "%u points now, %u at most; contact size %u", n, touchMax, touchSize);
    if (touchMax >= 2 && states[C_TOUCH].status != Status::Pass) set(C_TOUCH, Status::Pass, d);
    else detail(C_TOUCH, "%s", d);
  }
  if (!t.wasPressed()) return;
  if (t.y < HEAD_H && t.x > W / 2) {
    reportAll();
    showReport = true;
    drawHeader();
    return;
  }
  if (t.x < LIST_W && t.y >= LIST_Y) {
    if (showReport) {
      showReport = false;
      drawHeader();
    }
    const int row = (t.y - LIST_Y) / ROW_H;
    if (row >= 0 && row < C_COUNT) openCheck(static_cast<uint8_t>(row));
    return;
  }
  if (t.y >= BTN_Y && t.y < BTN_Y + BTN_H && t.x >= PANEL_X) {
    const int b = (t.x - PANEL_X) / (BTN_W + BTN_GAP);
    const bool yours = CHECKS[selected].verdict == Verdict::Yours;
    if (b == B_PASS && yours) set(selected, Status::Pass, nullptr);
    else if (b == B_FAIL && yours) set(selected, Status::Fail, nullptr);
    else if (b == B_SKIP) set(selected, Status::Skipped, nullptr);
    else if (b == B_ACTION && actionLabel(selected)) action(selected);
    drawButtons();
  }
}

// ---------------------------------------------------------------------------------------------------

void setup() {
  auto cfg = M5.config();
  cfg.serial_baudrate = 115200;  // UART0 on the M5-Bus (G37 TX, G38 RX)
  cfg.internal_spk = true;
  cfg.internal_mic = true;
  M5.begin(cfg);
  M5.setTouchButtonHeight(0);
  M5.Speaker.end();  // the speaker and the mics take the I2S port only while their check is open
  // landscape, 1280 x 720: the panel is portrait, which rotation turns it is the panel's to say
  for (uint8_t r : {1, 3, 0, 2}) {
    M5.Display.setRotation(r);
    if (M5.Display.width() > M5.Display.height()) break;
  }
  M5.Display.fillScreen(pal::BG);

  prefs.begin("fifth", false);
  logPrevious = esp_log_set_vprintf(logTee);

  // USB-C: the full-speed port as a composite MIDI (two cables) and CDC device (ARDUINO_USB_PORT=1)
  static const char* const cableNames[] = {"fifth", "fifth Config"};
  usbStarted = usbMidi.begin("fifth", "microcell", 2, cableNames);
  usbSerial.begin();
  // ARDUINO_USB_PORT=1 gives PHY0 (G24/25, the USB-C socket) to the FS OTG and moves USB Serial/JTAG
  // to PHY1, which is G26/27: the Tab5's I2S data out and bit clock. Its pads enabled there take
  // those pins from the I2S, and the speaker, the jack and the mics go quiet. Off with them.
  usb_serial_jtag_ll_phy_enable_pad(false);

  panel.setColorDepth(16);
  panel.setPsram(true);
  panel.createSprite(PANEL_W, PANEL_H);
  micBuf = static_cast<int16_t*>(heap_caps_malloc(MIC_SAMPLES * sizeof(int16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));

  pinMode(board::SYNC_OUT, OUTPUT);
  digitalWrite(board::SYNC_OUT, LOW);
  esp_timer_create_args_t targs = {};
  targs.callback = onTick;
  targs.name = "tick";
  esp_timer_create(&targs, &tickTimer);
  restartTiming();
  esp_timer_start_periodic(tickTimer, 1000);

  uartB.setTxBufferSize(256);
  uartC.setTxBufferSize(256);
  beginPortA();
  midiInBus.begin(uartB, board::MIDI_IN_RX, board::BUS_B_TX);
  uartC.begin(31250, SERIAL_8N1, -1, board::BUS_C_TX);

  checkChip();
  checkI2c();
  checkSd();
  startUsbHost();
  set(C_USB_DEVICE, Status::Running, "waiting for a computer on USB-C");
  set(C_MIDI_IN, Status::Running, "waiting for MIDI on Port A or G7");

  drawHeader();
  openCheck(C_CHIP);
  reportAll();
}

void loop() {
  M5.update();
  const uint32_t now = millis();
  handleTouch();
  pollUsbDevice();
  pollMidiIn();
  pollMic();
  pollWifi();

  static uint32_t slowMs = 0;
  if (now - slowMs >= 250) {
    slowMs = now;
    pollSensors();
    pollUsbHost();
    pollTiming();
  }

  static uint32_t frameMs = 0;
  const uint32_t frameEvery = selected == C_TIMING ? 0 : 33;
  if (now - frameMs >= frameEvery) {
    frameMs = now;
    drawPanel(now);
  }
  if (listDirty) {
    listDirty = false;
    drawList();
    drawHeader();
  }
}
