#if defined(STACKCHAN_KESHIN2D_DEMO) || defined(STACKCHAN_VOICE_KESHIN2D) || defined(KESHIN2D_HOST_TEST)

#include "RigRenderer.h"

#include <array>
#include <cmath>
#include <type_traits>

#if defined(__XTENSA__) && !defined(__clang__)
#pragma GCC optimize("O3")
#endif

namespace keshin2d {
namespace {

constexpr uint32_t kColorLanes = 0x07e0f81f;
constexpr uint32_t kColorRound = (16U << 21) | (16U << 11) | 16U;
constexpr int kTextureUnit = 4096;

uint32_t lanes(uint16_t color) {
  return (color | (uint32_t(color) << 16)) & kColorLanes;
}

uint16_t blend(uint16_t source, uint16_t dest, unsigned alpha) {
  const uint32_t mix = ((lanes(source) * alpha + lanes(dest) * (32 - alpha) + kColorRound) >> 5) & kColorLanes;
  return uint16_t(mix | (mix >> 16));
}

constexpr uint8_t kBayer4[16] = {
    0,  8,  2, 10,
   12,  4, 14,  6,
    3, 11,  1,  9,
   15,  7, 13,  5,
};

uint16_t multiply256(uint16_t color, uint16_t dest, unsigned alpha256, unsigned bayer) {
  const unsigned sr = (color >> 11) * alpha256 + 31U * (256 - alpha256);
  const unsigned sg = ((color >> 5) & 63) * alpha256 + 63U * (256 - alpha256);
  const unsigned sb = (color & 31) * alpha256 + 31U * (256 - alpha256);
  const unsigned red = (sr * (dest >> 11) + bayer * 496 + 248) / (31 * 256);
  const unsigned green = (sg * ((dest >> 5) & 63) + bayer * 1008 + 504) / (63 * 256);
  const unsigned blue = (sb * (dest & 31) + bayer * 496 + 248) / (31 * 256);
  return (std::min(red, 31U) << 11) | (std::min(green, 63U) << 5) | std::min(blue, 31U);
}

struct Vertex {
  float x, y, u, v;
};

struct Geometry {
  unsigned samples[4];
  int weights[4];
  float pivotX, pivotY, sine, cosine, lift, sway;
  RigTransform transform;

  Geometry(const RigScene& scene, RigPose pose, RigTransform view)
      : pivotX(scene.pivotX()), pivotY(scene.pivotY()), sine(std::sin(pose.roll)), cosine(std::cos(pose.roll)),
        lift(pose.lift), sway(pose.sway), transform(view) {
    const int x = (std::clamp(pose.yaw, -kHeadPoseLimit, kHeadPoseLimit) + kHeadPoseLimit) * 2;
    const int y = (std::clamp(pose.pitch, -kHeadPoseLimit, kHeadPoseLimit) + kHeadPoseLimit) * 2;
    const int col = std::min(x / 256, int(kPoseSide) - 2);
    const int row = std::min(y / 256, int(kPoseSide) - 2);
    const int u = x - col * 256, v = y - row * 256;
    samples[0] = row * kPoseSide + col;
    samples[1] = samples[0] + 1;
    samples[2] = samples[0] + kPoseSide;
    samples[3] = samples[2] + 1;
    weights[0] = (256 - u) * (256 - v);
    weights[1] = u * (256 - v);
    weights[2] = (256 - u) * v;
    weights[3] = u * v;
  }

  Rect posedBounds(Rect box, unsigned motion) const {
    if (motion == FixedPart) return box;
    const float swing = motion == HeadPart ? 0.0f : std::abs(sway);
    if (sine == 0 && lift == 0 && swing == 0) return box;
    const float w = box.w * 0.5f + swing, h = box.h * 0.5f;
    const float x = box.x + box.w * 0.5f - pivotX, y = box.y + h - pivotY;
    const float cx = pivotX + x * cosine - y * sine;
    const float cy = pivotY + x * sine + y * cosine + lift;
    const float halfWidth = w * std::abs(cosine) + h * std::abs(sine);
    const float halfHeight = w * std::abs(sine) + h * std::abs(cosine);
    const int left = std::floor(cx - halfWidth), top = std::floor(cy - halfHeight);
    const int right = int(std::ceil(cx + halfWidth)), bottom = int(std::ceil(cy + halfHeight));
    if (motion != AnchoredPart) return {left, top, right - left, bottom - top};
    // Anchored vertices can land between the fixed and transformed bounds.
    const int padding = std::ceil(swing);
    const int x0 = std::min(left, box.x - padding), y0 = std::min(top, box.y);
    return {x0, y0, std::max(right, box.x + box.w + padding) - x0,
            std::max(bottom, box.y + box.h) - y0};
  }

  Rect coverage(Rect box, unsigned motion) const {
    box = posedBounds(box, motion);
    if (transform.scale == 1 && transform.x == 0 && transform.y == 0) return box;
    const int left = std::floor(box.x * transform.scale + transform.x);
    const int top = std::floor(box.y * transform.scale + transform.y);
    const int right = std::ceil((box.x + box.w) * transform.scale + transform.x);
    const int bottom = std::ceil((box.y + box.h) * transform.scale + transform.y);
    return {left, top, right - left, bottom - top};
  }

  void row(const RigLayer& layer, unsigned r, Vertex* out) const {
    const size_t stride = layer.vertices() * 2;
    const size_t offset = r * layer.columns * 2;
    // Neutral vertices are stored at 1/16 pixel. Authored poses give
    // signed subpixel offsets, which are blended before rasterization.
    const int16_t* rest = layer.points + offset;
    const auto* poses = reinterpret_cast<const int8_t*>(layer.points + stride);
    const int8_t* a = poses + stride * samples[0] + offset;
    const int8_t* b = poses + stride * samples[1] + offset;
    const int8_t* c = poses + stride * samples[2] + offset;
    const int8_t* d = poses + stride * samples[3] + offset;
    const auto* anchors = reinterpret_cast<const uint8_t*>(poses + stride * kPoseSamples + offset);
    const auto coordinate = [&](unsigned i) {
      const int position = int(a[i]) * weights[0] + int(b[i]) * weights[1] +
                           int(c[i]) * weights[2] + int(d[i]) * weights[3];
      return rest[i] * (1.0f / 16) + position * (kDisplacementStep / (65536.0f * 16));
    };
    const float u = float(layer.width) / (layer.columns - 1);
    const float rowPosition = float(r) / (layer.rows - 1);
    const float v = float(layer.height) * rowPosition;
    float swing = 0;
    if (layer.motion == RearHair) swing = sway * rowPosition * rowPosition;
    if (layer.motion == HairTuft) swing = sway * (1 - rowPosition) * 0.65f;
    if (layer.motion == Earring) swing = sway * rowPosition * 0.20f;
    for (unsigned col = 0; col < layer.columns; ++col) {
      float x = coordinate(2 * col);
      float y = coordinate(2 * col + 1);
      if (layer.motion == AnchoredPart) {
        const float follow = anchors[2 * col] / 255.0f;
        const float drag = sway * int8_t(anchors[2 * col + 1]) / 127.0f;
        const float dx = x - pivotX, dy = y - pivotY;
        x += drag + follow * (dx * (cosine - 1) - dy * sine);
        y += follow * (dx * sine + dy * (cosine - 1) + lift);
      } else if (layer.motion != FixedPart && (sine != 0 || lift != 0 || swing != 0)) {
        const float dx = x + swing - pivotX, dy = y - pivotY;
        x = pivotX + dx * cosine - dy * sine;
        y = pivotY + dx * sine + dy * cosine + lift;
      }
      out[col] = {x * transform.scale + transform.x, y * transform.scale + transform.y, col * u, v};
    }
  }
};

int firstSample(float position) {
  // The triangle covers samples at (x + 0.5, y + 0.5). A shared edge belongs
  // to just one triangle, including where two translucent parts overlap.
  const float offset = position - 0.5f;
  const int integer = static_cast<int>(offset);
  return integer + (integer < offset);
}

template <unsigned Flags, bool RelaxMouth = false>
struct Rasterizer {
  Rect clip;
  int stride, firstRow;
  uint16_t* output;
  uint8_t* stencil;
  const uint32_t* palette;
  const uint16_t* texture;
  unsigned width, height, overlay;
  const uint16_t* smallerMouth = nullptr;
  unsigned mouthRelax = 0;
  bool linearSampling = false;

  uint16_t sampleFeature(unsigned texel, uint16_t background, uint8_t mask) const {
    const auto composite = [&](uint16_t index) {
      if (!index) return background;
      const uint32_t sample = palette[index];
      unsigned alpha = sample >> 16;
      if constexpr (Flags & ClippedToFace) alpha = (alpha * mask + 16) >> 5;
      if constexpr (Flags & BrowOverlay) alpha = (alpha * overlay + 16) >> 5;
      if (alpha == 32) return uint16_t(sample);
      if (!alpha) return background;
      return blend(sample, background, alpha);
    };
    const uint16_t current = composite(texture[texel]);
    if constexpr (RelaxMouth) return blend(composite(smallerMouth[texel]), current, mouthRelax);
    return current;
  }

  uint16_t filterFeature(int u, int v, uint16_t background, uint8_t mask) const {
    const int x = std::clamp(u - kTextureUnit / 2, 0, (int(width) - 1) * kTextureUnit);
    const int y = std::clamp(v - kTextureUnit / 2, 0, (int(height) - 1) * kTextureUnit);
    const unsigned wx = ((x & (kTextureUnit - 1)) + 64) >> 7;
    const unsigned wy = ((y & (kTextureUnit - 1)) + 64) >> 7;
    const unsigned texel = (y >> 12) * width + (x >> 12);
    // Composite each tap against the same pixel to keep translucent edges clean.
    const auto row = [&](unsigned start) {
      const uint16_t left = sampleFeature(start, background, mask);
      return wx ? blend(sampleFeature(start + 1, background, mask), left, wx) : left;
    };
    const uint16_t top = row(texel);
    return wy ? blend(row(texel + width), top, wy) : top;
  }

  void span(int y, int x, int end, int u, int v, int du, int dv) const {
    const int offset = (y - firstRow) * stride + x;
    uint16_t* pixel = output + offset;
    uint8_t* mask = stencil + offset;
    if constexpr (Flags & Multiply) {
      const int maxU = (int(width) - 1) * kTextureUnit;
      const int maxV = (int(height) - 1) * kTextureUnit;
      const uint8_t* bayerRow = kBayer4 + ((y & 3) << 2);
      for (; x < end; ++x, ++pixel, ++mask, u += du, v += dv) {
        if constexpr (Flags & ClippedToFace) {
          if (!*mask) continue;
        }
        const int fu = std::clamp(u - kTextureUnit / 2, 0, maxU);
        const int fv = std::clamp(v - kTextureUnit / 2, 0, maxV);
        const int tx = fu >> 12, ty = fv >> 12;
        const int tx1 = std::min(tx + 1, int(width) - 1);
        const int ty1 = std::min(ty + 1, int(height) - 1);
        const unsigned wx = ((fu & (kTextureUnit - 1)) + 256) >> 9;  // 0..8
        const unsigned wy = ((fv & (kTextureUnit - 1)) + 256) >> 9;  // 0..8
        const uint32_t s00 = palette[texture[ty * width + tx]];
        const uint32_t s10 = palette[texture[ty * width + tx1]];
        const uint32_t s01 = palette[texture[ty1 * width + tx]];
        const uint32_t s11 = palette[texture[ty1 * width + tx1]];
        const unsigned a00 = s00 >> 16, a10 = s10 >> 16, a01 = s01 >> 16, a11 = s11 >> 16;
        if (!(a00 | a10 | a01 | a11)) continue;
        const unsigned topA = a00 * (8 - wx) + a10 * wx;
        const unsigned botA = a01 * (8 - wx) + a11 * wx;
        unsigned alpha256 = (topA * (8 - wy) + botA * wy + 4) >> 3;  // 0..256
        if constexpr (Flags & ClippedToFace) alpha256 = (alpha256 * *mask + 16) >> 5;
        if (!alpha256) continue;
        // Pick color from the strongest non-empty tap so edges never bleed with transparent black.
        uint32_t best = s00;
        unsigned bestA = a00;
        if (a10 > bestA) { best = s10; bestA = a10; }
        if (a01 > bestA) { best = s01; bestA = a01; }
        if (a11 > bestA) { best = s11; }
        *pixel = multiply256(uint16_t(best), *pixel, alpha256, bayerRow[x & 3]);
      }
      return;
    }
    if constexpr (!(Flags & FaceStencil)) {
      if (linearSampling) {
        for (; x < end; ++x, ++pixel, ++mask, u += du, v += dv)
          *pixel = filterFeature(u, v, *pixel, *mask);
        return;
      }
    }
    for (; x < end; ++x, ++pixel, ++mask, u += du, v += dv) {
      const int tx = std::clamp(u >> 12, 0, int(width) - 1);
      const int ty = std::clamp(v >> 12, 0, int(height) - 1);
      const unsigned texel = ty * width + tx;
      const uint16_t index = texture[texel];
      if constexpr (RelaxMouth) {
        const uint16_t smaller = smallerMouth[texel];
        if (index == 0 && smaller == 0) continue;
        const auto composite = [&](uint16_t color) {
          const uint32_t sample = palette[color];
          return blend(sample, *pixel, ((sample >> 16) * *mask + 16) >> 5);
        };
        *pixel = blend(composite(smaller), composite(index), mouthRelax);
        continue;
      }
      if (index == 0) continue;
      const uint32_t sample = palette[index];
      unsigned alpha = sample >> 16;
      if constexpr (Flags & FaceStencil) *mask = std::max(*mask, uint8_t(alpha));
      if constexpr (Flags & ClippedToFace) alpha = (alpha * *mask + 16) >> 5;
      if constexpr (Flags & BrowOverlay) alpha = (alpha * overlay + 16) >> 5;
      if (alpha == 32) {
        *pixel = sample;
      } else if (alpha != 0) {
        *pixel = blend(sample, *pixel, alpha);
      }
    }
  }

  void triangle(Vertex a, Vertex b, Vertex c) const {
    if (b.y < a.y) std::swap(a, b);
    if (c.y < b.y) std::swap(b, c);
    if (b.y < a.y) std::swap(a, b);
    const int start = std::max(clip.y, firstSample(a.y));
    const int end = std::min(clip.y + clip.h, firstSample(c.y));
    if (start >= end) return;

    const float bx = b.x - a.x, by = b.y - a.y, cx = c.x - a.x, cy = c.y - a.y;
    const float area = bx * cy - cx * by;
    if (std::abs(area) < 1e-5f) return;
    const float scale = kTextureUnit / area;
    const float du = ((b.u - a.u) * cy - (c.u - a.u) * by) * scale;
    const float dv = ((b.v - a.v) * cy - (c.v - a.v) * by) * scale;
    const float uy = (bx * (c.u - a.u) - cx * (b.u - a.u)) * scale;
    const float vy = (bx * (c.v - a.v) - cx * (b.v - a.v)) * scale;
    const int duStep = static_cast<int>(du), dvStep = static_cast<int>(dv);
    const float longEdge = cx / cy;

    const auto rows = [&](Vertex first, Vertex last, int from, int until) {
      if (from >= until) return;
      const float shortEdge = (last.x - first.x) / (last.y - first.y);
      for (int y = from; y < until; ++y) {
        const float yCenter = y + 0.5f;
        const float dy = yCenter - a.y;
        const float xA = a.x + dy * longEdge;
        const float xB = first.x + (yCenter - first.y) * shortEdge;
        const int first = firstSample(std::min(xA, xB));
        const int x = std::max(clip.x, first);
        const int right = std::min(clip.x + clip.w, firstSample(std::max(xA, xB)));
        if (x >= right) continue;
        const float dx = (first + 0.5f) - a.x;
        const int u = static_cast<int>(a.u * kTextureUnit + du * dx + uy * dy) + (x - first) * duStep;
        const int v = static_cast<int>(a.v * kTextureUnit + dv * dx + vy * dy) + (x - first) * dvStep;
        span(y, x, right, u, v, duStep, dvStep);
      }
    };
    const int middle = std::clamp(firstSample(b.y), start, end);
    rows(a, b, start, middle);
    rows(b, c, middle, end);
  }
};

// Keep the two rows of vertex scratch out of drawRig's stack frame. Otherwise
// -O3 can inline one variant and reserve both that space and a callee's rows
// on the 6 KiB render task stack.
template <unsigned Flags, bool RelaxMouth>
[[gnu::noinline]] void drawLayer(const RigLayer& layer, const Geometry& pose, const Rasterizer<Flags, RelaxMouth>& raster,
               const SpeechMouth* speech = nullptr) {
  Vertex vertices[2][kMaxRigColumns];
  pose.row(layer, 0, vertices[0]);
  float verticalX = 0, verticalY = 0;
  if (speech && speech->verticalScale != 1) {
    pose.row(layer, layer.rows - 1, vertices[1]);
    const unsigned left = (layer.columns - 1) / 2, right = layer.columns / 2;
    const auto& a = vertices[0][left];
    const auto& b = vertices[0][right];
    const auto& c = vertices[1][left];
    const auto& d = vertices[1][right];
    const float change = (speech->verticalScale - 1) * .5f;
    verticalX = (c.x + d.x - a.x - b.x) * change;
    verticalY = (c.y + d.y - a.y - b.y) * change;
  }
  const auto resize = [&](Vertex* points, unsigned row) {
    if (!speech || speech->verticalScale == 1) return;
    const float fromLip = float(row) / (layer.rows - 1) - speech->anchorY;
    for (unsigned col = 0; col < layer.columns; ++col) {
      points[col].x += fromLip * verticalX;
      points[col].y += fromLip * verticalY;
    }
  };
  resize(vertices[0], 0);
  for (unsigned row = 1; row < layer.rows; ++row) {
    const auto* top = vertices[(row - 1) & 1];
    auto* bottom = vertices[row & 1];
    pose.row(layer, row, bottom);
    resize(bottom, row);
    for (unsigned col = 0; col + 1 < layer.columns; ++col) {
      const float low = std::min({top[col].y, top[col + 1].y, bottom[col].y, bottom[col + 1].y});
      const float high = std::max({top[col].y, top[col + 1].y, bottom[col].y, bottom[col + 1].y});
      if (low >= raster.clip.y + raster.clip.h || high < raster.clip.y + 0.5f) continue;
      raster.triangle(top[col], top[col + 1], bottom[col]);
      raster.triangle(top[col + 1], bottom[col + 1], bottom[col]);
    }
  }
}

bool overlaps(Rect first, Rect second) {
  return first.x < second.x + second.w && second.x < first.x + first.w &&
         first.y < second.y + second.h && second.y < first.y + first.h;
}

std::array<Vertex, 4> stageQuad(const RigLayer& layer, const Geometry& geometry,
                                const StagePart& part, float flex, float mouthHinge) {
  // Follow the base feature's local axes. Art that extends beyond the normal
  // lip rectangle still stays attached when the head turns.
  Vertex top[kMaxRigColumns], bottom[kMaxRigColumns];
  geometry.row(layer, 0, top);
  geometry.row(layer, layer.rows - 1, bottom);
  const unsigned mid = layer.columns / 2, lo = mid - 1, hi = std::min(mid + 1, layer.columns - 1);
  const auto* restTop = layer.points;
  const auto* restBottom = restTop + 2 * layer.columns * (layer.rows - 1);
  const auto restAverage = [&](unsigned i) { return (restTop[i] + restBottom[i]) / 32.0f; };
  const float x0 = restAverage(2 * mid), y0 = restAverage(2 * mid + 1);
  const float ux = restAverage(2 * hi) - restAverage(2 * lo);
  const float uy = restAverage(2 * hi + 1) - restAverage(2 * lo + 1);
  const float vx = (restBottom[2 * mid] - restTop[2 * mid]) / 16.0f;
  const float vy = (restBottom[2 * mid + 1] - restTop[2 * mid + 1]) / 16.0f;
  const float determinant = ux * vy - uy * vx;
  if (std::abs(determinant) < 0.001f) return {};
  const float inverse = 1 / determinant;
  const float cx = (top[mid].x + bottom[mid].x) * 0.5f;
  const float cy = (top[mid].y + bottom[mid].y) * 0.5f;
  const float bx = (top[hi].x + bottom[hi].x - top[lo].x - bottom[lo].x) * 0.5f;
  const float by = (top[hi].y + bottom[hi].y - top[lo].y - bottom[lo].y) * 0.5f;
  const float dx = bottom[mid].x - top[mid].x, dy = bottom[mid].y - top[mid].y;
  const auto point = [&](float x, float y, float u, float v) {
    x += part.x - x0;
    y += part.y - y0 + (y - part.spanY * mouthHinge) * flex;
    const float a = (x * vy - y * vx) * inverse;
    const float b = (y * ux - x * uy) * inverse;
    return Vertex{cx + bx * a + dx * b, cy + by * a + dy * b, u, v};
  };
  return {point(0, 0, 0, 0), point(part.spanX, 0, part.width, 0),
          point(0, part.spanY, 0, part.height), point(part.spanX, part.spanY, part.width, part.height)};
}

// Slide the lips over the inside of the mouth, retaining the line weight
// and the curve of the corners even when almost closed. The upper and lower
// strips share exactly the same edge, so no second outline can show through.
void drawClosingMouth(const std::array<Vertex, 4>& quad, const SpeechMouth& mouth,
                      const Rasterizer<ClippedToFace>& raster) {
  const auto& origin = quad[0];
  const float dx = (quad[1].x - origin.x) / raster.width;
  const float dy = (quad[1].y - origin.y) / raster.width;
  const float vx = (quad[2].x - origin.x) / raster.height;
  const float vy = (quad[2].y - origin.y) / raster.height;
  const auto column = [&](float u, LipSection lip) {
    const auto point = [&](float y, float v) {
      return Vertex{origin.x + u * dx + y * vx, origin.y + u * dy + y * vy, u, v};
    };
    const float upper = (lip.seam - lip.upper) * mouth.closure;
    const float lower = (lip.seam - lip.lower) * mouth.closure;
    const float split = (lip.upper + lip.lower + upper + lower) * .5f;
    return std::array<Vertex, 4>{point(upper, 0), point(split, split - upper),
        point(split, split - lower), point(raster.height + lower, raster.height)};
  };
  auto left = column(0, mouth.sections[0]);
  for (unsigned x = 0; x <= raster.width; ++x) {
    const auto right = column(std::min(x + .5f, float(raster.width)),
                              mouth.sections[std::min(x, raster.width - 1)]);
    for (unsigned i : {0u, 2u}) {
      raster.triangle(left[i], right[i], left[i + 1]);
      raster.triangle(right[i], right[i + 1], left[i + 1]);
    }
    left = right;
  }
}

Rect stageQuadBounds(const std::array<Vertex, 4>& quad) {
  const auto [a, b, c, d] = quad;
  const int left = std::floor(std::min({a.x, b.x, c.x, d.x}));
  const int top = std::floor(std::min({a.y, b.y, c.y, d.y}));
  const int right = std::ceil(std::max({a.x, b.x, c.x, d.x}));
  const int bottom = std::ceil(std::max({a.y, b.y, c.y, d.y}));
  return {left, top, right - left, bottom - top};
}

StagePart stagePartFor(StageFaceArt art, unsigned group, RigPose pose) {
  auto part = art.part(group);
  if (group != 1 || !pose.stageSpeechMouth || !part.pixels) return part;
  const auto rest = art.part(kStageRestMouth);
  if (!rest.pixels) return pose.mouth ? StagePart{} : part;
  if (!pose.mouth) return rest;
  // Change the opening of the authored mouth around its upper lip. No
  // crossfade between ink outlines, even on a held note.
  const float opening = (pose.mouth - pose.mouthRelax / 32.0f) / kMouthCount;
  const float width = pose.stageFace == StageFace::Astonished ? 0.34f + 0.66f * opening : 0.52f + 0.48f * opening;
  const float height = 0.14f + 0.86f * opening;
  part.x += part.spanX * (1 - width) * 0.5f;
  part.y += part.spanY * (1 - height) * 0.26f;
  part.spanX *= width;
  part.spanY *= height;
  return part;
}

std::array<Vertex, 4> posedStagePart(const RigLayer& layer, const Geometry& geometry,
                                     StageFaceArt art, StagePart part, RigPose pose) {
  const float flex = layer.group == 1 && !pose.stageSpeechMouth ? pose.stageMouthFlex / 64.0f : 0.0f;
  // The painted cartoon shout overlaps the chin. Keep its bottom edge down
  // while the opening changes, so the chin line does not flash through.
  return stageQuad(layer, geometry, part, flex, art.mouthOutsideFace() ? 0.88f : 0.24f);
}

void shadeStageFace(Rect clip, Rect face, int tint, int stride, int firstRow,
                    uint16_t* output, const uint8_t* stencil) {
  const int amount = std::abs(tint);
  const uint16_t color = tint > 0 ? 0xf34b : 0x296b;
  const int cr = (color >> 11) & 31, cg = (color >> 5) & 63, cb = color & 31;
  const int left = std::max(clip.x, face.x), right = std::min(clip.x + clip.w, face.x + face.w);
  const int top = std::max(clip.y, face.y), bottom = std::min(clip.y + clip.h, face.y + face.h);
  if (left >= right || top >= bottom) return;
  const int gradient = std::max(1, face.h * 2 / 3);
  for (int y = top; y < bottom; ++y) {
    const int distance = tint > 0 ? y - face.y : face.y + face.h - y;
    const int alpha16 = std::clamp((distance - face.h / 4) * amount * 16 / gradient, 0, amount * 16);
    if (!alpha16) continue;
    const int base = (y - firstRow) * stride;
    const uint8_t* bayerRow = kBayer4 + ((y & 3) << 2);
    for (int x = left; x < right; ++x) {
      const int s = stencil[base + x];
      if (!s) continue;
      const int w = (s * alpha16 + 16) >> 5;  // 0..512
      if (!w) continue;
      const int bias = (bayerRow[x & 3] << 5) + 16;  // 4x4 Bayer rounding in [16, 496]
      const uint16_t dst = output[base + x];
      const int dr = (dst >> 11) & 31, dg = (dst >> 5) & 63, db = dst & 31;
      const int r = (dr * (512 - w) + cr * w + bias) >> 9;
      const int g = (dg * (512 - w) + cg * w + bias) >> 9;
      const int b = (db * (512 - w) + cb * w + bias) >> 9;
      output[base + x] = uint16_t((std::clamp(r, 0, 31) << 11) |
                                  (std::clamp(g, 0, 63) << 5) |
                                  std::clamp(b, 0, 31));
    }
  }
}

[[gnu::noinline]] void drawStageTear(const RigLayer& eye, const Geometry& geometry, Rect clip, unsigned opacity, uint8_t phase,
                   bool drops, int stride, int firstRow, uint16_t* output, const uint8_t* stencil) {
  Vertex edge[kMaxRigColumns];
  geometry.row(eye, eye.rows - 1, edge);
  const auto outer = edge[eye.group == 2 ? 0 : eye.columns - 1];
  const auto middle = edge[eye.columns / 2];
  const float size = eye.height * geometry.transform.scale;
  const float x0 = 0.66f * middle.x + 0.34f * outer.x;
  const float flowing = uint8_t(phase + (eye.group == 2 ? 0 : 83)) / 255.0f;
  const float fall = drops ? (0.14f + 0.24f * flowing) * size : 0.0f;
  const float y0 = 0.66f * middle.y + 0.34f * outer.y - 0.34f * size + fall;
  const float length = (drops ? 0.20f : 0.55f) * size * (0.72f + 0.28f * opacity / 32);
  const float drift = (outer.x - middle.x) * 0.13f;
  const float radius = std::clamp(0.062f * size, 1.2f, 3.4f);
  const float visibility = drops ? std::min({1.0f, 0.30f + 5.0f * flowing, 4.6f * (1.0f - flowing)}) : 1.0f;
  const int bottom = std::min(clip.y + clip.h, int(std::ceil(y0 + length)));
  for (int y = std::max(clip.y, int(std::floor(y0))); y < bottom; ++y) {
    const float t = std::clamp((y + 0.5f - y0) / length, 0.0f, 1.0f);
    const float x = x0 + drift * t * t;
    const float w = radius * (drops ? std::sqrt(t * (1 - t)) * (1.5f + 0.8f * t) :
                                      std::min({1.0f, t * 13 + 0.3f, (1 - t) * 9}));
    const float highlight = std::max(0.0f, 1.0f - 7.0f * std::abs(t - (drops ? 0.42f : flowing)));
    const uint16_t water = drops ? blend(0xc6dc, 0xe7ff, std::lround(18 * highlight)) :
                                   blend(0xe7ff, 0x7d9f, std::lround(25 * highlight));
    const int first = std::max(clip.x, int(std::floor(x - w)));
    const int last = std::min(clip.x + clip.w, int(std::ceil(x + w)));
    const int base = (y - firstRow) * stride;
    for (int col = first; col < last; ++col) {
      const float delta = col + 0.5f - x;
      const float edgeCoverage = std::clamp(w + 0.6f - std::abs(delta), 0.0f, 1.0f);
      const unsigned alpha = std::lround(stencil[base + col] * opacity * edgeCoverage * visibility / 32);
      if (alpha) output[base + col] = blend(delta < -0.18f * radius ? 0xe7ff : water,
                                             output[base + col], alpha);
    }
  }
}

std::array<Vertex, 4> waveQuad(const WaveFrame& wave, const WaveTexture& layer, unsigned part) {
  float x = wave.x, y = wave.y, angle = wave.elbow;
  if (part == PropCover) {
    x = wave.coverX;
    y = wave.coverY;
    angle = 0;
  } else if (part == Palm) {
    const float s = std::sin(angle), c = std::cos(angle);
    const auto& hand = *wave.hand;
    x += (hand.wristX * c - hand.wristY * s) * wave.scale;
    y += (hand.wristX * s + hand.wristY * c) * wave.scale;
    angle += wave.wrist;
  }
  const float s = std::sin(angle) * wave.scale, c = std::cos(angle) * wave.scale;
  const auto point = [&](float u, float v) {
    const float dx = layer.x + u, dy = layer.y + v;
    return Vertex{x + dx * c - dy * s, y + dx * s + dy * c, u, v};
  };
  return {point(0, 0), point(layer.width, 0), point(0, layer.height),
          point(layer.width, layer.height)};
}

unsigned variant(unsigned group, RigPose pose) {
  if (group == 1) return pose.mouth;
  const unsigned eye = (group == 3 || group == 5) && pose.leftEyes < kGazeCount + kBlinkCount
      ? pose.leftEyes : pose.eyes;
  if (group <= 3) return eye;
  if (eye < kGazeCount) return eye / kGazeColumns;
  return eye - kGazeCount + kGazeRows;
}

}  // namespace

Rect motionDamage(const RigScene& scene, Rect canvas, RigPose first, RigPose next, RigTransform transform) {
  const Geometry before(scene, first, transform), after(scene, next, transform);
  int left = canvas.w, top = canvas.h, right = 0, bottom = 0;
  for (unsigned i = 0; i < scene.layerCount(); ++i) {
    if (!scene.moves(i)) continue;
    const Rect box = scene.bounds(i);
    const unsigned motion = scene.motion(i);
    const Rect a = before.coverage(box, motion), b = after.coverage(box, motion);
    left = std::min({left, a.x, b.x});
    top = std::min({top, a.y, b.y});
    right = std::max({right, a.x + a.w, b.x + b.w});
    bottom = std::max({bottom, a.y + a.h, b.y + b.h});
  }
  left = std::max(0, (left - 1) & ~1);
  top = std::max(0, (top - 1) & ~1);
  right = std::min(canvas.w, (right + 2) & ~1);
  bottom = std::min(canvas.h, (bottom + 2) & ~1);
  return {left, top, std::max(0, right - left), std::max(0, bottom - top)};
}

Rect waveDamage(Rect canvas, const WaveFrame& wave) {
  if (!wave.hand) return {};
  float left = canvas.w, top = canvas.h, right = 0, bottom = 0;
  for (unsigned i = 0; i < WaveLayerCount; ++i) {
    const auto& layer = wave.hand->layers[i];
    if (!layer.pixels || (i == PropCover && !wave.coverOpacity)) continue;
    for (const auto& p : waveQuad(wave, layer, i)) {
      left = std::min(left, p.x);
      top = std::min(top, p.y);
      right = std::max(right, p.x);
      bottom = std::max(bottom, p.y);
    }
  }
  const int x = std::max(0, (int(std::floor(left)) - 1) & ~1);
  const int y = std::max(0, (int(std::floor(top)) - 1) & ~1);
  const int endX = std::min(canvas.w, (int(std::ceil(right)) + 2) & ~1);
  const int endY = std::min(canvas.h, (int(std::ceil(bottom)) + 2) & ~1);
  return {x, y, std::max(0, endX - x), std::max(0, endY - y)};
}

Rect stageFaceDamage(const RigScene& scene, Rect canvas, RigPose pose, RigTransform transform,
                     StageFaceArt art, const SpeechMouth& speech) {
  if (!art.record && !speech.painted.pixels) return {};
  const Geometry geometry(scene, pose, transform);
  int left = canvas.w, top = canvas.h, right = 0, bottom = 0;
  for (unsigned i = 0; i < scene.layerCount(); ++i) {
    const RigLayer layer = scene.layer(i);
    const bool painted = layer.group == 1 && speech.painted.pixels;
    const StagePart part = painted ? speech.painted : stagePartFor(art, layer.group, pose);
    if (!part.pixels) continue;
    const Rect box = stageQuadBounds(painted ? stageQuad(layer, geometry, part, 0, 0) :
                                    posedStagePart(layer, geometry, art, part, pose));
    left = std::min(left, box.x);
    top = std::min(top, box.y);
    right = std::max(right, box.x + box.w);
    bottom = std::max(bottom, box.y + box.h);
  }
  const int x = std::max(0, (left - 1) & ~1), y = std::max(0, (top - 1) & ~1);
  const int endX = std::min(canvas.w, (right + 2) & ~1);
  const int endY = std::min(canvas.h, (bottom + 2) & ~1);
  return {x, y, std::max(0, endX - x), std::max(0, endY - y)};
}

void drawRig(const RigScene& scene, Rect canvas, Rect clip, uint16_t* output, uint8_t* stencil,
             const uint16_t* features, unsigned expression, unsigned browOverlay, RigPose pose,
             int firstBufferRow, uint16_t background, RigTransform transform, const WaveFrame& wave,
             StageFaceArt stage, Rgb565Order order, const WaveFrame& secondHand, uint8_t formLight,
             const SpeechMouth& speech
#if defined(STACKCHAN_COREP4X)
             , const std::atomic<bool>* cancel
#endif
             ) {
  const int clipBottom = clip.y + clip.h;
  for (int y = clip.y; y < clipBottom; ++y) {
    const size_t offset = (y - firstBufferRow) * canvas.w + clip.x;
    std::fill_n(output + offset, clip.w, background);
    std::memset(stencil + offset, 0, clip.w);
  }

  const Geometry geometry(scene, pose, transform);
  unsigned tearLayers[] = {scene.layerCount(), scene.layerCount()};
  const bool addTears = pose.stageTears && (!stage.record || !stage.hasPaintedTears());
  for (unsigned i = 0; i < scene.layerCount(); ++i) {
#if defined(STACKCHAN_COREP4X)
    if (cancel && cancel->load(std::memory_order_relaxed)) return;
#endif
    const RigLayer layer = scene.layer(i);
    if (!(layer.expressions & (1U << expression)) || (layer.flags & HairOverlay)) continue;
    if (addTears && (layer.group == 2 || layer.group == 3))
      tearLayers[layer.group - 2] = i;
    const bool drawSpeechMouth = layer.group == 1 && speech.texture;
    const bool drawPaintedMouth = layer.group == 1 && speech.painted.pixels;
    const StagePart part = drawPaintedMouth ? speech.painted :
        drawSpeechMouth ? StagePart{} : stagePartFor(stage, layer.group, pose);
    if (part.pixels) {
      const unsigned overlay = drawPaintedMouth ? 0 : stage.browOpacity();
      if ((layer.flags & BrowOverlay) && !overlay) continue;
      const auto quad = drawPaintedMouth ? stageQuad(layer, geometry, part, 0, 0) :
          posedStagePart(layer, geometry, stage, part, pose);
      if (!overlaps(stageQuadBounds(quad), clip)) continue;
      const auto* palette = drawPaintedMouth ? speech.paintedPalette : stage.palette;
      if (drawPaintedMouth && speech.sections && speech.closure > 0) {
        drawClosingMouth(quad, speech, {clip, canvas.w, firstBufferRow, output, stencil,
            palette, part.pixels, part.width, part.height, 0, nullptr, 0, true});
        continue;
      }
      const auto draw = [&](auto flags) {
        const Rasterizer<decltype(flags)::value> raster{clip, canvas.w, firstBufferRow, output, stencil,
            palette, part.pixels, part.width, part.height, overlay, nullptr, 0, true};
        raster.triangle(quad[0], quad[1], quad[2]);
        raster.triangle(quad[1], quad[3], quad[2]);
      };
      if (layer.flags & BrowOverlay) draw(std::integral_constant<unsigned, BrowOverlay>{});
      else if ((layer.flags & ClippedToFace) && (drawPaintedMouth || !stage.mouthOutsideFace()))
        draw(std::integral_constant<unsigned, ClippedToFace>{});
      else draw(std::integral_constant<unsigned, 0>{});
      continue;
    }
    const Rect support = geometry.coverage(scene.bounds(i), layer.motion);
    if (((layer.flags & BrowOverlay) && browOverlay == 0) || !overlaps(support, clip)) continue;
    const auto* texture = drawSpeechMouth ? speech.texture :
        layer.group ? scene.feature(layer, features, variant(layer.group, pose)) : layer.texture;
    const unsigned blendFlags = layer.flags & ~(LinearSampling | HairTint | HairOverlay);
#if defined(STACKCHAN_COREP4X)
    // Sample the original eye, brow and mouth textures at device resolution.
    const bool linear = layer.group != 0 || (layer.flags & LinearSampling);
#else
    const bool linear = (layer.flags & LinearSampling) != 0;
#endif
    if (layer.group == 1 && blendFlags == ClippedToFace && pose.mouthRelax &&
        pose.mouth > 0 && pose.mouth <= kMouthCount) {
      const auto* smaller = drawSpeechMouth ? speech.relaxedTexture :
          scene.feature(layer, features, pose.mouth - 1);
      if (smaller && smaller != texture) {
        drawLayer(layer, geometry, Rasterizer<ClippedToFace, true>{
            clip, canvas.w, firstBufferRow, output, stencil, scene.palette(), texture, layer.width,
            layer.height, browOverlay, smaller, std::min<unsigned>(pose.mouthRelax, 32), linear},
            drawSpeechMouth ? &speech : nullptr);
        continue;
      }
    }
    const auto draw = [&](auto flags) {
      constexpr unsigned mode = decltype(flags)::value;
      drawLayer(layer, geometry, Rasterizer<mode>{clip, canvas.w, firstBufferRow, output, stencil, scene.palette(),
                                                texture, layer.width, layer.height, browOverlay, nullptr, 0, linear},
                drawSpeechMouth ? &speech : nullptr);
    };
    using NoFlags = std::integral_constant<unsigned, 0>;
    switch (blendFlags) {
      case FaceStencil: draw(std::integral_constant<unsigned, FaceStencil>{}); break;
      case ClippedToFace: draw(std::integral_constant<unsigned, ClippedToFace>{}); break;
      case ClippedToFace | Multiply: draw(std::integral_constant<unsigned, ClippedToFace | Multiply>{}); break;
      case BrowOverlay: draw(std::integral_constant<unsigned, BrowOverlay>{}); break;
      default: draw(NoFlags{}); break;
    }
    if (pose.stageTint && blendFlags == FaceStencil)
      shadeStageFace(clip, support, pose.stageTint, canvas.w, firstBufferRow, output, stencil);
  }
  for (const auto i : tearLayers) {
    if (i < scene.layerCount())
      drawStageTear(scene.layer(i), geometry, clip, pose.stageTears, pose.stageTearPhase, pose.stageTearDrops,
                    canvas.w, firstBufferRow, output, stencil);
  }

  const auto drawHand = [&](const WaveFrame& hand) {
    if (!hand.hand) return;
    const auto drawOverlay = [&](unsigned i, auto flags) {
      const auto& layer = hand.hand->layers[i];
      if (!layer.pixels) return;
      const auto quad = waveQuad(hand, layer, i);
      const Rasterizer<decltype(flags)::value> draw{clip, canvas.w, firstBufferRow, output, stencil,
          hand.hand->palette, layer.pixels, unsigned(layer.width), unsigned(layer.height),
          hand.coverOpacity, nullptr, 0, true};
      draw.triangle(quad[0], quad[1], quad[2]);
      draw.triangle(quad[1], quad[3], quad[2]);
    };
    // The cover uses the same opacity weighting as the brow highlight layer.
    if (hand.coverOpacity) drawOverlay(PropCover, std::integral_constant<unsigned, BrowOverlay>{});
    for (unsigned i = SleeveBack; i <= Cuff; ++i)
      drawOverlay(i, std::integral_constant<unsigned, 0>{});
  };
  drawHand(wave);
  drawHand(secondHand);

  if (formLight) {
    const unsigned light = std::min<unsigned>(formLight, 32);
    for (int y = clip.y; y < clipBottom; ++y) {
      auto* row = output + (y - firstBufferRow) * canvas.w + clip.x;
      for (int x = 0; x < clip.w; ++x) {
        if (row[x] != background) row[x] = blend(0xf7df, row[x], light);
      }
    }
  }

  const int fade = canvas.h / 9;
  for (int y = clip.y; y < clipBottom; ++y) {
    const size_t offset = (y - firstBufferRow) * canvas.w + clip.x;
    const int fadeRow = y - (canvas.h - fade);
    const unsigned shade = fadeRow <= 0 ? 0U : std::lround(32.0f * std::pow(float(fadeRow) / (fade - 1), 1.5f));
    auto* row = output + offset;
    if (order == Rgb565Order::HighByteFirst) {
      auto* bytes = reinterpret_cast<uint8_t*>(row);
      for (int x = 0; x < clip.w; ++x) {
        const uint16_t rgb = shade ? blend(background, row[x], shade) : row[x];
        bytes[2 * x] = rgb >> 8;
        bytes[2 * x + 1] = rgb;
      }
    } else if (shade) {
      for (int x = 0; x < clip.w; ++x) row[x] = blend(background, row[x], shade);
    }
  }
}

Rect featureDamage(const RigScene& scene, Rect canvas, RigPose pose, bool eyesChanged, bool mouthChanged,
                   RigTransform transform, uint32_t expressionPair) {
  const Geometry geometry(scene, pose, transform);
  float left = canvas.w, top = canvas.h, right = 0, bottom = 0;
  for (unsigned i = 0; i < scene.layerCount(); ++i) {
    const RigLayer layer = scene.layer(i);
    if (layer.group == 0) {
      // Expression-specific artwork (blush, shadows, sweat) can extend
      // outside the eye and mouth meshes. Include outgoing layers too.
      const auto visible = layer.expressions & expressionPair;
      if (!visible || (visible == expressionPair && !(layer.flags & BrowOverlay))) continue;
    } else if (layer.group == 1 ? !mouthChanged : !eyesChanged) continue;
    Vertex vertices[kMaxRigColumns];
    for (unsigned row = 0; row < layer.rows; ++row) {
      geometry.row(layer, row, vertices);
      for (unsigned col = 0; col < layer.columns; ++col) {
        const auto p = vertices[col];
        left = std::min(left, p.x);
        right = std::max(right, p.x);
        top = std::min(top, p.y);
        bottom = std::max(bottom, p.y);
      }
    }
  }
  const int x = std::max(0, (int(std::floor(left)) - 1) & ~1);
  const int y = std::max(0, (int(std::floor(top)) - 1) & ~1);
  const int endX = std::min(canvas.w, (int(std::ceil(right)) + 2) & ~1);
  const int endY = std::min(canvas.h, (int(std::ceil(bottom)) + 2) & ~1);
  return {x, y, std::max(0, endX - x), std::max(0, endY - y)};
}

}  // namespace keshin2d

#endif
