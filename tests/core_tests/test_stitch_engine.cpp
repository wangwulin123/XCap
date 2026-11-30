// 拼接引擎（T2.3d）：追加新增行、无变化计数、中断保留
#include "StitchEngine.h"
#include "TestRunner.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <vector>

namespace {

std::filesystem::path MakeTempDir() {
  static int counter = 0;
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  std::filesystem::path dir = std::filesystem::temp_directory_path() /
                              ("xcap_stitch_test_" + std::to_string(stamp) + "_" +
                               std::to_string(++counter));
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  return dir;
}

uint32_t Mix(uint32_t a, uint32_t b) {
  uint32_t h = a * 0x9E3779B1u + b * 0x85EBCA77u;
  h ^= h >> 15;
  h *= 0x2545F491u;
  h ^= h >> 13;
  return h;
}

xcap::Bitmap MakeTallImage(int width, int height, uint32_t seed = 1) {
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
      const int columnBias =
          static_cast<int>(Mix(seed * 7u + static_cast<uint32_t>(x), 99) % 13u) - 6;
      const int noise =
          static_cast<int>(Mix(static_cast<uint32_t>(x) * 13u + seed, static_cast<uint32_t>(y)) % 9u) -
          4;
      int v = std::clamp(melody[static_cast<size_t>(y)] + columnBias + noise, 0, 255);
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

TEST(stitch_engine_appends_revealed_rows) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(64, 900);
  const int width = tall.width;

  xcap::StitchEngine engine(dir);
  EXPECT_TRUE(engine.Start(CropRows(tall, 0, 300)));
  EXPECT_EQ(300, engine.totalHeight());
  EXPECT_EQ(1, engine.frameCount());

  EXPECT_TRUE(engine.AddFrame(CropRows(tall, 40, 300)) == xcap::StitchStatus::Appended);
  EXPECT_EQ(340, engine.totalHeight());  // 300 + 40 行新内容
  EXPECT_EQ(2, engine.frameCount());
  EXPECT_EQ(0, engine.noChangeCount());

  // 新增的 40 行就是下一帧底部 40 行（tall 的 300..339 行）
  const std::vector<uint32_t> all = engine.buffer()->Materialize();
  ASSERT_EQ(static_cast<size_t>(width * 340), all.size());
  for (int y = 300; y < 340; ++y) {
    EXPECT_EQ(tall.pixels[static_cast<size_t>(y) * width], all[static_cast<size_t>(y) * width]);
  }

  // 再滚 24 行：继续追加
  EXPECT_TRUE(engine.AddFrame(CropRows(tall, 64, 300)) == xcap::StitchStatus::Appended);
  EXPECT_EQ(364, engine.totalHeight());
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST(stitch_engine_counts_no_change_frames) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(48, 700);
  const xcap::Bitmap frame = CropRows(tall, 0, 300);

  xcap::StitchEngine engine(dir);
  ASSERT_TRUE(engine.Start(frame));
  EXPECT_TRUE(engine.AddFrame(frame) == xcap::StitchStatus::NoChange);
  EXPECT_TRUE(engine.AddFrame(frame) == xcap::StitchStatus::NoChange);
  EXPECT_TRUE(engine.AddFrame(frame) == xcap::StitchStatus::NoChange);
  EXPECT_EQ(3, engine.noChangeCount());
  EXPECT_EQ(300, engine.totalHeight());
  EXPECT_FALSE(engine.broken());

  // 出现新内容后计数清零，继续追加
  const auto probe = xcap::MatchVerticalShift(engine.previous(), CropRows(tall, 30, 300));
  EXPECT_EQ(30, probe.offset);
  EXPECT_TRUE(probe.matched);
  EXPECT_TRUE(engine.AddFrame(CropRows(tall, 30, 300)) == xcap::StitchStatus::Appended);
  EXPECT_EQ(0, engine.noChangeCount());
  EXPECT_EQ(330, engine.totalHeight());
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST(stitch_engine_breaks_on_unmatched_frame_and_keeps_partial) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(48, 700);
  const xcap::Bitmap other = MakeTallImage(48, 700, 2);

  xcap::StitchEngine engine(dir);
  ASSERT_TRUE(engine.Start(CropRows(tall, 0, 300)));
  EXPECT_TRUE(engine.AddFrame(CropRows(tall, 20, 300)) == xcap::StitchStatus::Appended);
  const int heightBeforeBreak = engine.totalHeight();

  // 完全不相干的帧：中断，保留已拼接部分，不再追加
  EXPECT_TRUE(engine.AddFrame(CropRows(other, 300, 300)) == xcap::StitchStatus::Broken);
  EXPECT_TRUE(engine.broken());
  EXPECT_EQ(heightBeforeBreak, engine.totalHeight());
  EXPECT_TRUE(engine.AddFrame(CropRows(tall, 60, 300)) == xcap::StitchStatus::Broken);
  EXPECT_EQ(heightBeforeBreak, engine.totalHeight());
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST(stitch_engine_rejects_invalid_frames) {
  xcap::StitchEngine engine;
  xcap::Bitmap empty;
  EXPECT_FALSE(engine.Start(empty));
  EXPECT_EQ(0, engine.totalHeight());
}
