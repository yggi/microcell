#pragma once
// The microSD card, mounted the one way the Tab5 takes it (the hardware test found it, 2026-12-14).
// The card sits on the P4's SDMMC slot 0 (IOMUX: CLK 43, CMD 44, D0-D3 39-42), whose pads are powered
// by the P4's on-chip LDO channel 4: Espressif's m5stack_tab5 BSP mounts it 4-bit at
// SDMMC_FREQ_HIGHSPEED with sd_pwr_ctrl_new_on_chip_ldo(.ldo_chan_id = 4) (esp-bsp
// bsp/m5stack_tab5/src/bsp_storage.c @ master, 2026-12-14; read). Arduino's SD_MMC defaults the P4 to
// SDR50 and, once a power channel is set, tries UHS-I's 1.8 V switch: a Tab5 run (2026-12-14) failed
// there with "failed to set clk". So the frequency is given. Tried in order until one mounts:
// 4-bit at 40 MHz, 4-bit at 20 MHz, 1-bit at 20 MHz (all with LDO 4), then SPI on the same pins as
// M5's Tab5 example has them (CS 42, SCK 43, MOSI 44, MISO 39, 25 MHz; docs.m5stack.com).
// FAT32 only: Arduino 4.0's FATFS is built without exFAT, so an exFAT card mounts nowhere.
#include <Arduino.h>
#include <SD.h>
#include <SD_MMC.h>
#include <SPI.h>

namespace fifth {
namespace card {

inline SPIClass& spi() {
  static SPIClass s(FSPI);
  return s;
}
inline fs::FS*& fsPtr() {
  static fs::FS* f = nullptr;
  return f;
}
inline const char*& wayPtr() {
  static const char* w = "";
  return w;
}

inline bool mountSdmmc(bool oneBit, int khz, const char* way) {
  SD_MMC.end();
  SD_MMC.setPowerChannel(4);
  if (!SD_MMC.begin("/sdcard", oneBit, false, khz)) return false;
  fsPtr() = &SD_MMC;
  wayPtr() = way;
  return true;
}

// Mounts the card (again, if it was); false when no card answers or its file system is not FAT32.
inline bool mount() {
  fsPtr() = nullptr;
  SD.end();
  if (mountSdmmc(false, SDMMC_FREQ_HIGHSPEED, "SDMMC 4-bit 40 MHz")) return true;
  if (mountSdmmc(false, SDMMC_FREQ_DEFAULT, "SDMMC 4-bit 20 MHz")) return true;
  if (mountSdmmc(true, SDMMC_FREQ_DEFAULT, "SDMMC 1-bit 20 MHz")) return true;
  SD_MMC.end();
  spi().begin(43, 39, 44, 42);
  if (SD.begin(42, spi(), 25000000)) {
    fsPtr() = &SD;
    wayPtr() = "SPI 25 MHz";
    return true;
  }
  spi().end();
  return false;
}

inline fs::FS* fs() { return fsPtr(); }
inline const char* way() { return wayPtr(); }
inline uint64_t sizeMb() {
  if (!fsPtr()) return 0;
  return (fsPtr() == &SD ? SD.cardSize() : SD_MMC.cardSize()) / (1024 * 1024);
}

// Bytes free on it, 0 where none is mounted
inline uint64_t freeBytes() {
  if (!fsPtr()) return 0;
  return fsPtr() == &SD ? SD.totalBytes() - SD.usedBytes() : SD_MMC.totalBytes() - SD_MMC.usedBytes();
}

// What to tell someone whose card did not mount.
inline const char* notMountedWhy() { return "no card, or not FAT32 (exFAT cards cannot be read: format it FAT32)"; }

}  // namespace card
}  // namespace fifth
