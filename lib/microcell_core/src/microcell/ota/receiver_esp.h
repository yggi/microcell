#pragma once
// ota/receiver.h on the chip: the spare slot by ESP-IDF's OTA API, signatures by mbedTLS against
// ota/keys.h, the reboot into the new app (which must then be confirmed by the host), and the
// reboot into the ROM's download mode for a full flash over USB.
//
// A device's main.cpp writes, once at file scope after MC_OTA_HEALTH():
//   MC_OTA_UPDATES("chipcell", 2);        // its id and identity model, as its DeviceDecl says
// then, in setup(), protocol.setExtension(&updates) and updates.setVersion(<its version>);
// passes the port each SysEx came on to protocol.handleSysEx(); and calls
// mc::ota::serviceUpdates(updates, health) in loop().
#include <Arduino.h>
#include <esp_ota_ops.h>
#include <mbedtls/ecdsa.h>
#include <mbedtls/ecp.h>
#include <soc/rtc_cntl_reg.h>
#include <microcell/log.h>
#include "health_esp.h"
#include "keys.h"
#include "receiver.h"

#if CONFIG_TINYUSB_ENABLED && __has_include("esp32-hal-tinyusb.h")
#include "esp32-hal-tinyusb.h"
#define MC_OTA_TINYUSB_BOOTLOADER 1
#endif

#if CONFIG_IDF_TARGET_ESP32S3
#define MC_OTA_CHIP_ID 9
#elif CONFIG_IDF_TARGET_ESP32C3
#define MC_OTA_CHIP_ID 5
#elif CONFIG_IDF_TARGET_ESP32S2
#define MC_OTA_CHIP_ID 2
#else
#define MC_OTA_CHIP_ID 0
#endif

// The tag the release tool and the receiver look for ("MCIMG1:<id>"), and the receiver that keeps
// it referenced (so the linker can't drop it).
#define MC_OTA_UPDATES(deviceId, model)                                                          \
  extern "C" __attribute__((used)) const char mc_image_tag[] = "MCIMG1:" deviceId;             \
  static mc::ota::EspFlash mcOtaFlash;                                                           \
  static mc::ota::KeyVerifier mcOtaVerifier;                                                     \
  static mc::ota::Receiver updates(mcOtaFlash, mcOtaVerifier, mc_image_tag + 7, (model), MC_OTA_CHIP_ID)

namespace mc::ota {

class EspFlash : public Flash {
public:
  uint32_t slotSize() override {
    const esp_partition_t* p = esp_ota_get_next_update_partition(nullptr);
    return p ? p->size : 0;
  }

  bool begin(uint32_t size) override {
    abort();
    part = esp_ota_get_next_update_partition(nullptr);
    if (!part || size > part->size) return false;
    // Erased as it is written, so no single call blocks for the whole slot.
    const esp_err_t e = esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &handle);
    if (e != ESP_OK) {
      logPrintf("ota: esp_ota_begin on %s: %s", part->label, esp_err_to_name(e));
      return false;
    }
    open = true;
    return true;
  }

  bool write(const uint8_t* d, size_t n) override { return open && esp_ota_write(handle, d, n) == ESP_OK; }

  bool finish() override {
    if (!open) return false;
    open = false;
    esp_err_t e = esp_ota_end(handle); // validates the image (its segments and appended hash)
    if (e == ESP_OK) e = esp_ota_set_boot_partition(part);
    if (e != ESP_OK) logPrintf("ota: finishing on %s: %s", part->label, esp_err_to_name(e));
    return e == ESP_OK;
  }

  void abort() override {
    if (open) esp_ota_abort(handle);
    open = false;
  }

private:
  const esp_partition_t* part = nullptr;
  esp_ota_handle_t handle = 0;
  bool open = false;
};

class KeyVerifier : public Verifier {
public:
  bool verify(const uint8_t hash[32], const uint8_t sig[64]) override {
    for (const keys::Key* k = keys::TRUSTED; k->name; ++k) {
      if (verifyWith(k->point, hash, sig)) {
        logPrintf("ota: signed by the %s key", k->name);
        return true;
      }
    }
    return false;
  }

private:
  static bool verifyWith(const uint8_t point[65], const uint8_t hash[32], const uint8_t sig[64]) {
    mbedtls_ecp_group grp;
    mbedtls_ecp_point q;
    mbedtls_mpi r, s;
    mbedtls_ecp_group_init(&grp);
    mbedtls_ecp_point_init(&q);
    mbedtls_mpi_init(&r);
    mbedtls_mpi_init(&s);
    const bool ok = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1) == 0 &&
                    mbedtls_ecp_point_read_binary(&grp, &q, point, 65) == 0 &&
                    mbedtls_mpi_read_binary(&r, sig, 32) == 0 && mbedtls_mpi_read_binary(&s, sig + 32, 32) == 0 &&
                    mbedtls_ecdsa_verify(&grp, hash, 32, &q, &r, &s) == 0;
    mbedtls_mpi_free(&s);
    mbedtls_mpi_free(&r);
    mbedtls_ecp_point_free(&q);
    mbedtls_ecp_group_free(&grp);
    return ok;
  }
};

// Reboots into the ROM's download mode: a full flash over USB (esptool) needs no buttons.
inline void enterBootloader() {
  logPrintf("ota: rebooting into download mode");
  delay(300);
#if MC_OTA_TINYUSB_BOOTLOADER
  usb_persist_restart(RESTART_BOOTLOADER); // hands the USB PHY back to the ROM first
#else
  REG_WRITE(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
  esp_restart();
#endif
}

// In loop(): an update gone quiet abandoned, the host's confirmation passed on, and the reboots.
inline void serviceUpdates(Receiver& rx, Health& health) {
  rx.tick(millis());
  rx.setPending(health.isPending());
  if (rx.takeConfirm()) health.pass(CHECK_HOST);
  if (rx.takeReboot()) {
    requireHostAfterReboot(); // the new app is kept only once the host that sent it says so
    logPrintf("ota: update written (%lu bytes), rebooting into it", static_cast<unsigned long>(rx.receivedBytes()));
    delay(300);
    esp_restart();
  }
  if (rx.takeBootloader()) enterBootloader();
}

} // namespace mc::ota
