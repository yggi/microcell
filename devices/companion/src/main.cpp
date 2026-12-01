#include "launchkey_mk4.h"
#include "usb_midi_host.h"
#include <Arduino.h>
#include <M5Unified.h>

// AtomS3R Grove Port (HY2.0-4P) -> M5Stack Unit MIDI (SAM2695)
// Press the AtomS3R screen button to test both TX=G2 and TX=G1 live,
// then lock in the working pin pair here.
constexpr int SAM_RX_PIN = 1;
constexpr int SAM_TX_PIN = 2;

UsbMidiHost usbMidi;

struct ChannelState {
  uint8_t program = 0;
  uint8_t bank = 0;
  uint8_t volume = 100;
  uint8_t pan = 64;
  uint8_t reverb = 40;
  uint8_t chorus = 0;
  uint8_t cutoff = 64;
  uint8_t resonance = 64;
};

ChannelState samState[17];
uint8_t activeChannel = 1;
bool dawInitialized = false;

// --- Raw UART MIDI helpers for SAM2695 ---
void samSend3(uint8_t status, uint8_t d1, uint8_t d2) {
  uint8_t buf[3] = {status, uint8_t(d1 & 0x7F), uint8_t(d2 & 0x7F)};
  Serial2.write(buf, 3);
}

void samSend2(uint8_t status, uint8_t d1) {
  uint8_t buf[2] = {status, uint8_t(d1 & 0x7F)};
  Serial2.write(buf, 2);
}

void samSetProgram(uint8_t ch, uint8_t bank, uint8_t prog) {
  uint8_t c = (ch - 1) & 0x0F;
  samSend3(0xB0 | c, 0, bank);
  samSend2(0xC0 | c, prog);
}

void samSendCC(uint8_t ch, uint8_t cc, uint8_t val) {
  samSend3(0xB0 | ((ch - 1) & 0x0F), cc, val);
}

void samSendMasterVolumeMax() {
  const uint8_t masterVol[] = {0xF0, 0x7F, 0x7F, 0x04, 0x01, 0x00, 0x7F, 0xF7};
  Serial2.write(masterVol, sizeof(masterVol));
}

// --- AtomS3R 128x128 LCD Status ---
void drawAtomScreen(const char *statusLine) {
  auto &lcd = M5.Display;
  lcd.fillScreen(TFT_BLACK);
  lcd.setTextColor(TFT_CYAN, TFT_BLACK);
  lcd.setTextSize(1);
  lcd.setCursor(4, 4);
  lcd.println("LK4 -> SAM2695");

  lcd.setTextColor(dawInitialized ? TFT_GREEN : TFT_YELLOW, TFT_BLACK);
  lcd.setCursor(4, 20);
  lcd.println(statusLine);

  const auto &st = samState[activeChannel];
  lcd.setTextColor(TFT_WHITE, TFT_BLACK);
  lcd.setCursor(4, 42);
  lcd.printf("CH:   %2d\n", activeChannel);
  lcd.setCursor(4, 56);
  lcd.printf("PROG: %3d\n", st.program);
  lcd.setCursor(4, 70);
  lcd.printf("VOL:  %3d\n", st.volume);
  lcd.setCursor(4, 84);
  lcd.printf("REV:  %3d\n", st.reverb);
  lcd.setCursor(4, 98);
  lcd.printf("CUT:  %3d\n", st.cutoff);
}

// --- Launchkey OLED & Pad Sync (Port 1 = DAW Port) ---
void syncLaunchkeyUI() {
  for (uint8_t i = 0; i < 8; ++i) {
    uint8_t ch = i + 1;
    bool sel = (ch == activeChannel);
    auto sysex = lk4::buildPadRgbSysEx(lk4::PAD_TOP_ROW[i], 0x00,
                                       sel ? 0x7F : 0x10, sel ? 0x20 : 0x40);
    usbMidi.send(1, sysex.data(), sysex.size());
  }

  char line1[24];
  char line2[24];
  snprintf(line1, sizeof(line1), "SAM CH %d", activeChannel);
  snprintf(line2, sizeof(line2), "PRG %03d VOL %03d",
           samState[activeChannel].program, samState[activeChannel].volume);

  auto cfg = lk4::buildDisplayConfigSysEx(0x20, 0x01);
  auto t0 = lk4::buildDisplayTextSysEx(0x20, 0x00, line1);
  auto t1 = lk4::buildDisplayTextSysEx(0x20, 0x01, line2);
  usbMidi.send(1, cfg.data(), cfg.size());
  usbMidi.send(1, t0.data(), t0.size());
  usbMidi.send(1, t1.data(), t1.size());
}

void initLaunchkeyDawMode() {
  const uint8_t dawOn[3] = {0x9F, lk4::DAW_MODE_NOTE, 0x7F};
  usbMidi.send(1, dawOn, sizeof(dawOn));
  delay(20);
  dawInitialized = true;
  syncLaunchkeyUI();
  drawAtomScreen("DAW Mode Active");
}

void handleEncoder(uint8_t cc, uint8_t value) {
  auto &st = samState[activeChannel];
  switch (cc) {
  case 21:
    st.program = value;
    samSetProgram(activeChannel, st.bank, st.program);
    break;
  case 22:
    st.bank = value;
    samSetProgram(activeChannel, st.bank, st.program);
    break;
  case 23:
    st.volume = value;
    samSendCC(activeChannel, 7, st.volume);
    break;
  case 24:
    st.pan = value;
    samSendCC(activeChannel, 10, st.pan);
    break;
  case 25:
    st.reverb = value;
    samSendCC(activeChannel, 91, st.reverb);
    break;
  case 26:
    st.chorus = value;
    samSendCC(activeChannel, 93, st.chorus);
    break;
  case 27:
    st.cutoff = value;
    samSendCC(activeChannel, 74, st.cutoff);
    break;
  case 28:
    st.resonance = value;
    samSendCC(activeChannel, 71, st.resonance);
    break;
  default:
    return;
  }
  syncLaunchkeyUI();
  drawAtomScreen("Param Updated");
}

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  drawAtomScreen("Waiting USB...");

  M5.Ex_I2C.release();
  Serial2.begin(31250, SERIAL_8N1, SAM_RX_PIN, SAM_TX_PIN);
  delay(600);

  samSendMasterVolumeMax();
  samSetProgram(activeChannel, 0, 0);
  samSendCC(activeChannel, 7, 115);

  usbMidi.begin();
}

void loop() {
  M5.update();
  usbMidi.task();

  if (M5.BtnA.wasPressed()) {
    uint8_t ch = (activeChannel - 1) & 0x0F;
    drawAtomScreen("SAM Test Note");
    samSend3(0x90 | ch, 60, 115);
    delay(250);
    samSend3(0x80 | ch, 60, 0);
    initLaunchkeyDawMode();
  }

  if (usbMidi.isConnected() && !dawInitialized) {
    delay(250);
    initLaunchkeyDawMode();
  } else if (!usbMidi.isConnected() && dawInitialized) {
    dawInitialized = false;
    drawAtomScreen("USB Disconnected");
  }

  UsbMidiEvent ev;
  while (usbMidi.popEvent(ev)) {
    uint8_t msgType = ev.status & 0xF0;
    uint8_t ch = (activeChannel - 1) & 0x0F;

    char dbg[32];
    snprintf(dbg, sizeof(dbg), "P%d %02X %d %d", ev.port, ev.status, ev.data1,
             ev.data2);
    drawAtomScreen(dbg);

    if (msgType == 0x90 && ev.data2 > 0) {
      // DAW Port (Port 1) top-row pads select active SAM2695 channel
      if (ev.port == 1 && ev.data1 >= lk4::PAD_TOP_ROW[0] &&
          ev.data1 <= lk4::PAD_TOP_ROW[7]) {
        activeChannel = (ev.data1 - lk4::PAD_TOP_ROW[0]) + 1;
        syncLaunchkeyUI();
        drawAtomScreen("Channel Switched");
        continue;
      }
      samSend3(0x90 | ch, ev.data1, ev.data2);
    } else if (msgType == 0x80 || (msgType == 0x90 && ev.data2 == 0)) {
      samSend3(0x80 | ch, ev.data1, ev.data2);
    } else if (msgType == 0xB0) {
      if (ev.data1 >= lk4::ENCODER_CC_START &&
          ev.data1 <= lk4::ENCODER_CC_END) {
        handleEncoder(ev.data1, ev.data2);
      } else {
        samSendCC(activeChannel, ev.data1, ev.data2);
      }
    } else if (msgType == 0xE0) {
      samSend3(0xE0 | ch, ev.data1, ev.data2);
    }
  }
}
