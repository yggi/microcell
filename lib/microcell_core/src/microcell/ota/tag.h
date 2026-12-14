#pragma once
// The tag every released firmware carries, "MCIMG1:<device id>" (docs/releases.md): the release tool
// checks a build for it, and the flasher finds it in a device's flash over serial to tell which
// device a board runs. A device with updates over SysEx gets it from MC_OTA_UPDATES (receiver_esp.h);
// one without writes, once at file scope:
//   MC_IMAGE_TAG("companion");
// A constructor (kept by the linker, as every one in .init_array is) reads it, so --gc-sections
// can't drop it.
#define MC_IMAGE_TAG(deviceId)                                                                   \
  extern "C" __attribute__((used)) const char mc_image_tag[] = "MCIMG1:" deviceId;             \
  namespace {                                                                                    \
  struct McImageTagKeep {                                                                        \
    McImageTagKeep() { __asm__ __volatile__("" : : "r"(mc_image_tag) : "memory"); }               \
  } mcImageTagKeep;                                                                              \
  }
