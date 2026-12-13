#pragma once
// ota/health.h on the chip: the Arduino core's early check deferred, the running app's OTA state
// read at boot, and the verdict carried out with ESP-IDF's app rollback.
//
// Each device's main.cpp writes MC_OTA_HEALTH() once at file scope, calls health.begin() at the
// top of setup(), reports its checks, and calls health.step() in loop().
//
// The prebuilt Arduino libraries enable CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE (esp32-arduino-lib-
// builder configs/defconfig.common, release/v5.3, read 2026-12-13); a build without it stops here.
#include <Arduino.h>
#include <esp_ota_ops.h>
#include <nvs.h>
#include <microcell/log.h>
#include "health.h"

#ifndef CONFIG_APP_ROLLBACK_ENABLE
#error "microcell needs app rollback (CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE); this core's sdkconfig lacks it"
#endif

// The Arduino core marks a pending app valid during init unless this says to wait
// (cores/esp32/esp32-hal-misc.c, initArduino); a strong definition replaces its weak one.
// A test build that must be rolled back, for proving rollback on a unit (docs/releases.md): 1 never
// reports setup, so the deadline passes; 2 crashes 5 s after boot. Either only while pending.
#ifndef MC_OTA_SELFTEST
#define MC_OTA_SELFTEST 0
#endif

#define MC_OTA_HEALTH()                                    \
  extern "C" bool verifyRollbackLater() { return true; }  \
  static mc::ota::Health health

namespace mc::ota {

// Kept in NVS across the reboot into a new app: whether the host that sent it must confirm it.
inline bool hostFlag(bool clear) {
  nvs_handle_t h;
  if (nvs_open("mc_ota", NVS_READWRITE, &h) != ESP_OK) return false;
  uint8_t v = 0;
  nvs_get_u8(h, "host", &v);
  if (clear && v) {
    nvs_erase_key(h, "host");
    nvs_commit(h);
  }
  nvs_close(h);
  return v != 0;
}

inline void requireHostAfterReboot() {
  nvs_handle_t h;
  if (nvs_open("mc_ota", NVS_READWRITE, &h) != ESP_OK) return;
  nvs_set_u8(h, "host", 1);
  nvs_commit(h);
  nvs_close(h);
}

class Health {
public:
  HealthPolicy policy;

  // At the top of setup(): reads whether this app was just updated.
  void begin(uint32_t requiredChecks = BASE_CHECKS) {
    esp_ota_img_states_t state;
    const esp_partition_t* running = esp_ota_get_running_partition();
    const bool pending = running && esp_ota_get_state_partition(running, &state) == ESP_OK &&
                         state == ESP_OTA_IMG_PENDING_VERIFY;
    // An update over SysEx is kept only once its host confirms it (ota/receiver_esp.h).
    if (hostFlag(true) && pending) requiredChecks |= checkBit(CHECK_HOST);
    policy.begin(pending, requiredChecks, millis());
    if (pending) {
      logPrintf("ota: new firmware on %s, pending verify: %lu s to pass checks 0x%08lx", running->label,
                static_cast<unsigned long>(policy.deadlineMs / 1000), static_cast<unsigned long>(requiredChecks));
    }
  }

  void pass(uint8_t check) {
    if (MC_OTA_SELFTEST == 1 && check == CHECK_SETUP) return;
    policy.pass(check);
  }
  void fail(uint8_t check) { policy.fail(check); }
  void require(uint8_t check) { policy.require(check); }
  bool isPending() const { return policy.isPending(); }

  // In loop(): reports the loop running, then keeps or rolls back once the policy decides.
  void step() {
    if (!policy.isPending()) return;
    if (MC_OTA_SELFTEST == 2 && millis() > 5000) {
      logPrintf("ota: self-test build crashing on purpose");
      abort();
    }
    policy.pass(CHECK_LOOP);
    switch (policy.step(millis())) {
      case Verdict::Keep:
        if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) logPrintf("ota: checks passed, firmware kept");
        else logPrintf("ota: checks passed, but marking it valid failed");
        break;
      case Verdict::RollBack:
        logPrintf("ota: failed 0x%08lx, outstanding 0x%08lx: rolling back",
                  static_cast<unsigned long>(policy.failures()), static_cast<unsigned long>(policy.outstanding()));
        delay(200);
        esp_ota_mark_app_invalid_rollback_and_reboot(); // returns only if there is nothing to go back to
        logPrintf("ota: no previous firmware to roll back to; keeping this one");
        break;
      default:
        break;
    }
  }
};

} // namespace mc::ota
