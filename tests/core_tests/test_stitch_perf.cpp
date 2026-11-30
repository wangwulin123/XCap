// 拼接性能基准（T2.3e）：1080p 帧单次匹配耗时（Debug ≤40ms，Release ≤25ms）
#include "NccMatcher.h"
#include "TestRunner.h"

#include <algorithm>
#include <chrono>
#include <vector>

namespace {

uint32_t Mix(uint32_t a, uint32_t b) {
  uint32_t h = a * 0x9E3779B1u + b * 0x85EBCA77u;
  h ^= h >> 15;
  h *= 0x2545F491u;
  h ^= h >> 13;
  return h;
}

xcap::Bitmap MakeTallImage(int width, int height, uint32_t seed) {
  std::vector<int> melody(static_cast<size_t>(height));
  int value = 128;
  for (int y = 0; y < height; ++y) {
    const int step = static_cast<int>(Mix(seed, static_cast<uint32_t>(y)) % 11u) - 5;
    value = std::clamp(value + step, 8, 248);
    melody[static_cast<size_t>(y)] = value;
  }
  xcap::Bitmap bitmap;
  bitmap.width = width;
  bitmap.height = height;
  bitmap.pixels.resize(static_cast<size_t>(width) * height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      int v = std::clamp(melody[static_cast<size_t>(y)] +
                             static_cast<int>(Mix(seed * 7u + static_cast<uint32_t>(x), 99) % 13u) - 6,
                         0, 255);
      bitmap.pixels[static_cast<size_t>(y) * width + x] =
          (0xFFu << 24) | (static_cast<uint32_t>(v) << 16) | (static_cast<uint32_t>(v) << 8) |
          static_cast<uint32_t>(v);
    }
  }
  return bitmap;
}

xcap::Bitmap CropRows(const xcap::Bitmap& source, int y0, int height) {
  xcap::Bitmap out;
  out.width = source.width;
  out.height = height;
  out.pixels.resize(static_cast<size_t>(source.width) * height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < source.width; ++x) {
      out.pixels[static_cast<size_t>(y) * source.width + x] =
          source.pixels[static_cast<size_t>(y0 + y) * source.width + x];
    }
  }
  return out;
}

}  // namespace

TEST(stitch_match_performance_1080p) {
  const xcap::Bitmap tall = MakeTallImage(1920, 2200, 3);
  const xcap::Bitmap prev = CropRows(tall, 0, 1080);
  const xcap::Bitmap next = CropRows(tall, 120, 1080);

  const auto start = std::chrono::steady_clock::now();
  const xcap::MatchOutcome result = xcap::MatchVerticalShift(prev, next);
  const double elapsedMs =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

  EXPECT_TRUE(result.matched);
  EXPECT_EQ(120, result.offset);
  std::printf("    1080p 单帧匹配 %.1f ms\n", elapsedMs);
#ifdef NDEBUG
  EXPECT_TRUE(elapsedMs <= 25.0);
#else
  EXPECT_TRUE(elapsedMs <= 40.0);
#endif
}
