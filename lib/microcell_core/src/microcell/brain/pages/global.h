#pragma once
#include <microcell/surface/page.h>
#include "../surface_core.h"

namespace mc {
namespace brain {

class GlobalPage : public mc::surface::Page {
public:
  using Mode = ux::Mode;
  using Bank = ux::Bank;
  using Pads = ux::Pads;

  explicit GlobalPage(Core& core) : ctx(core) {}

  // The page (microcell/surface/page.h)
  void press(uint8_t pad, uint8_t) override { onGlobalPad(pad); }
  void turn(uint8_t enc, int val, bool isRel) override { applyGlobalEncoder(enc, val, isRel); }
  void render(ux::Rgb* px, uint8_t, uint32_t) override { renderGlobal(px); }
  void values(char out[8][6]) const override {
    snprintf(out[0], 6, "%.5s", mc::music::SCALE_NAMES[static_cast<uint8_t>(ctx.transpose.scale)]);
    mc::music::formatNote(ctx.transpose.rootNote, out[1], 6);
    snprintf(out[2], 6, "%.5s", mc::music::QUANT_NAMES[static_cast<uint8_t>(ctx.transpose.quantize)]);
  }

  // --- GlobalTools ---
  void onGlobalPad(uint8_t idx) {
    switch (idx) {
      case ux::pad::GLOBAL_WIFI:  ctx.wifiToggleReq = true; break;
      case ux::pad::GLOBAL_PANIC: ctx.triggerPanic(); break;
      case ux::pad::GLOBAL_BASS_SPLIT:
        ctx.transpose.bassFollowSplit = !ctx.transpose.bassFollowSplit;
        ctx.transpose.save();
        ctx.showPopup("Bass Split", ctx.transpose.bassFollowSplit ? "T1 plays on transpose" : "OFF");
        break;
      default: break;
    }
    ctx.padsDirty = ctx.statDirty = true;
  }

  void applyGlobalEncoder(uint8_t enc, int val, bool isRel) {
    char vBuf[16];
    switch (enc) {
      case 0: {
        int sc = ctx.turnIdx(static_cast<int>(ctx.transpose.scale), val, isRel, 0, static_cast<int>(mc::ScaleType::Count) - 1);
        ctx.transpose.scale = static_cast<mc::ScaleType>(sc);
        ctx.showPopup("Scale", mc::music::SCALE_NAMES[sc]);
        break;
      }
      case 1:
        ctx.transpose.rootNote = static_cast<uint8_t>(ctx.turnIdx(ctx.transpose.rootNote, val, isRel, 24, 72));
        mc::music::formatNote(ctx.transpose.rootNote, vBuf, sizeof(vBuf));
        ctx.showParamBar("Transpose Root", vBuf, ctx.transpose.rootNote, 24, 72);
        break;
      case 2: {
        int q = ctx.turnIdx(static_cast<int>(ctx.transpose.quantize), val, isRel, 0, static_cast<int>(mc::QuantizeMode::Count) - 1);
        ctx.transpose.quantize = static_cast<mc::QuantizeMode>(q);
        ctx.showPopup("Transpose Quant", mc::music::QUANT_NAMES[q]);
        break;
      }
      default: return;
    }
    ctx.transpose.save();
    ctx.statDirty = true;
  }

  void renderGlobal(ux::Rgb* px) {
    px[ux::pad::GLOBAL_WIFI]       = {0x00, 0x25, 0x78};
    px[ux::pad::GLOBAL_PANIC]      = {0x68, 0x00, 0x00};
    px[ux::pad::GLOBAL_BASS_SPLIT] = ctx.transpose.bassFollowSplit ? ux::Rgb{0x7F, 0x00, 0x20} : ux::Rgb{0x18, 0x00, 0x06};
  }

private:
  Core& ctx;
};

}  // namespace brain
}  // namespace mc
