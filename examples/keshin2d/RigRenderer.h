#pragma once

#include "Character.h"
#include "RigPack.h"
#include "StageFacePack.h"
#include "WavePack.h"
#if defined(STACKCHAN_COREP4X)
#include <atomic>
#endif

namespace keshin2d {

inline constexpr uint16_t kRigBackground = characterInfo(kDefaultCharacter).background;

struct RigPose {
  int yaw = 0;
  int pitch = 0;
  unsigned eyes = kCenterGaze;
  unsigned mouth = 0;
  unsigned leftEyes = kGazeCount + kBlinkCount;
  float roll = 0;
  float lift = 0;
  float sway = 0;
  uint8_t mouthRelax = 0;  // Blend toward the adjacent smaller speech opening, out of 32.
  int8_t stageTint = 0;     // Negative shades the brow, positive warms the lower face.
  uint8_t stageTears = 0;   // Opacity out of 32.
  uint8_t stageTearPhase = 0;
  bool stageTearDrops = false;
  StageFace stageFace = StageFace::None;
  int8_t stageMouthFlex = 0;  // Change in height as a fraction of 64.
  bool stageSpeechMouth = false;
};

struct RigTransform {
  float scale = 1;
  float x = 0, y = 0;

  static RigTransform fit(Rect source, Rect canvas) {
    const float scale = std::min(float(canvas.w) / source.w, float(canvas.h) / source.h);
    return {scale, (canvas.w - source.w * scale) * 0.5f, (canvas.h - source.h * scale) * 0.5f};
  }
};

// Local AI uses an aligned texture for a closed expression, or the two
// edges of the original painting for a mouth that is already open at rest.
struct LipSection {
  float upper, lower, seam;
};

struct SpeechMouth {
  const uint16_t* texture = nullptr;
  const uint16_t* relaxedTexture = nullptr;
  float verticalScale = 1, anchorY = .5f;
  StagePart painted;
  const uint32_t* paintedPalette = nullptr;
  const LipSection* sections = nullptr;
  float closure = 0;
};

inline bool operator==(RigTransform a, RigTransform b) {
  return a.scale == b.scale && a.x == b.x && a.y == b.y;
}

Rect motionDamage(const RigScene& scene, Rect canvas, RigPose first, RigPose next, RigTransform transform = {});
Rect waveDamage(Rect canvas, const WaveFrame& wave);
Rect stageFaceDamage(const RigScene& scene, Rect canvas, RigPose pose, RigTransform transform,
                     StageFaceArt art, const SpeechMouth& speech = {});

enum class Rgb565Order : uint8_t { Native, HighByteFirst };

// Rasterize each textured part in the model's original draw order. The
// caller owns a full RGB565 image and a one-byte-per-pixel stencil.
void drawRig(const RigScene& scene, Rect canvas, Rect clip, uint16_t* output, uint8_t* stencil,
             const uint16_t* features, unsigned expression, unsigned browOverlay, RigPose pose,
             int firstBufferRow = 0, uint16_t background = kRigBackground, RigTransform transform = {},
             const WaveFrame& wave = {}, StageFaceArt stage = {},
             Rgb565Order order = Rgb565Order::HighByteFirst, const WaveFrame& secondHand = {},
             uint8_t formLight = 0, const SpeechMouth& speech = {}
#if defined(STACKCHAN_COREP4X)
             , const std::atomic<bool>* cancel = nullptr
#endif
             );

Rect featureDamage(const RigScene& scene, Rect canvas, RigPose pose, bool eyesChanged, bool mouthChanged,
                   RigTransform transform = {}, uint32_t expressionPair = 0);

// Only valid with the same head pose, camera and lighting on both frames.
inline Rect expressionDamage(const RigScene& scene, Rect canvas, RigPose pose, unsigned before, unsigned after,
                             RigTransform transform) {
  return featureDamage(scene, canvas, pose, true, true, transform, (1u << before) | (1u << after));
}

}  // namespace keshin2d
