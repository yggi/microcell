#pragma once
// A new firmware proves itself before it is kept (docs/releases.md, "Rollback"). After an update
// the bootloader starts the new app as "pending verify"; until the app marks itself valid, any
// reset (a crash, the watchdog, a power cut) boots the previous app again. This is the decision,
// pure: which checks the device requires, how long the app must run before it is trusted, and by
// when it must have passed them. ota/health_esp.h carries it out on the chip.
#include <cstdint>

namespace mc::ota {

// Checks every device can report; a device's own start at DEVICE_CHECKS (bits 8 to 31).
enum Check : uint8_t {
  CHECK_SETUP = 0,     // setup() returned
  CHECK_CONTROLS = 1,  // the controls table is sound (its manifest can be served)
  CHECK_LOOP = 2,      // loop() keeps running (reported each pass)
  CHECK_HOST = 3,      // a host said so (OTA_CONFIRM over SysEx; required only where asked)
  DEVICE_CHECKS = 8,
};

constexpr uint32_t checkBit(uint8_t check) { return 1u << check; }

// What every device requires by default.
constexpr uint32_t BASE_CHECKS = checkBit(CHECK_SETUP) | checkBit(CHECK_CONTROLS) | checkBit(CHECK_LOOP);

enum class Verdict : uint8_t {
  NotPending,  // this app was not just updated (or was already decided): nothing to do
  Waiting,     // pending: checks or time outstanding
  Keep,        // mark the app valid now
  RollBack,    // mark it invalid and reboot into the previous app now
};

struct HealthPolicy {
  uint32_t settleMs = 10000;   // the app must run at least this long after boot
  uint32_t deadlineMs = 60000; // and pass every required check by then

  // At boot: whether the running app is pending verify, and the checks it must pass.
  void begin(bool pendingVerify, uint32_t requiredChecks, uint32_t nowMs) {
    pending = pendingVerify;
    required = requiredChecks;
    passed = 0;
    failed = 0;
    startMs = nowMs;
    decided = false;
  }

  void pass(uint8_t check) { passed |= checkBit(check); }
  // A failed check rolls back at the next step, whatever else passed.
  void fail(uint8_t check) { failed |= checkBit(check); }
  void require(uint8_t check) { required |= checkBit(check); }

  // Called from loop(): Keep or RollBack exactly once, else Waiting or NotPending.
  Verdict step(uint32_t nowMs) {
    if (!pending || decided) return Verdict::NotPending;
    const uint32_t up = nowMs - startMs;
    if (failed) return decide(Verdict::RollBack);
    if ((passed & required) == required && up >= settleMs) return decide(Verdict::Keep);
    if (up >= deadlineMs) return decide(Verdict::RollBack);
    return Verdict::Waiting;
  }

  bool isPending() const { return pending && !decided; }
  uint32_t outstanding() const { return required & ~passed; }
  uint32_t failures() const { return failed; }

private:
  Verdict decide(Verdict v) {
    decided = true;
    return v;
  }

  bool pending = false;
  bool decided = false;
  uint32_t required = BASE_CHECKS;
  uint32_t passed = 0;
  uint32_t failed = 0;
  uint32_t startMs = 0;
};

} // namespace mc::ota
