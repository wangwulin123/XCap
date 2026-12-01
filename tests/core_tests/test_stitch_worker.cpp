// 拼接工作线程（T2.3 性能修复）：整帧入队 → 后台拼接 → 结果回投 → 导出
#include "StitchWorker.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <vector>

#include "TestRunner.h"

namespace {

std::filesystem::path MakeTempDir() {
  static int counter = 0;
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  std::filesystem::path dir = std::filesystem::temp_directory_path() /
                              ("xcap_stitch_worker_test_" + std::to_string(stamp) + "_" +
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
      const int noise = static_cast<int>(
                            Mix(static_cast<uint32_t>(x) * 13u + seed, static_cast<uint32_t>(y)) %
                            9u) -
                        4;
      const int v = std::clamp(melody[static_cast<size_t>(y)] + columnBias + noise, 0, 255);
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

TEST(stitch_worker_appends_queued_frame_and_materializes) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(64, 900);
  xcap::StitchWorker worker;
  std::mutex outcomeMutex;
  std::vector<xcap::StitchFrameOutcome> outcomes;
  worker.SetResultCallback([&](const xcap::StitchFrameOutcome& outcome) {
    std::lock_guard<std::mutex> lock(outcomeMutex);
    outcomes.push_back(outcome);
  });

  ASSERT_TRUE(worker.Start(dir, xcap::StitchConfig{}, CropRows(tall, 0, 300)));
  EXPECT_TRUE(worker.hasSession());
  EXPECT_TRUE(worker.running());
  EXPECT_EQ(300, worker.stats().totalHeight);
  EXPECT_EQ(1, worker.stats().frameCount);

  ASSERT_TRUE(worker.EnqueueFrame(CropRows(tall, 40, 300)));
  worker.WaitIdle();
  EXPECT_EQ(340, worker.stats().totalHeight);
  EXPECT_EQ(2, worker.stats().frameCount);
  EXPECT_EQ(64, worker.stats().width);
  {
    std::lock_guard<std::mutex> lock(outcomeMutex);
    ASSERT_EQ(static_cast<size_t>(1), outcomes.size());
    EXPECT_TRUE(outcomes.front().status == xcap::StitchStatus::Appended);
    EXPECT_EQ(340, outcomes.front().stats.totalHeight);
  }

  std::vector<uint32_t> pixels;
  int width = 0;
  int height = 0;
  ASSERT_TRUE(worker.Materialize(&pixels, &width, &height));
  EXPECT_EQ(64, width);
  EXPECT_EQ(340, height);
  ASSERT_EQ(static_cast<size_t>(64 * 340), pixels.size());
  // 追加的行必须就是下一帧底部 40 行
  for (int y = 300; y < 340; ++y) {
    EXPECT_EQ(tall.pixels[static_cast<size_t>(y) * 64], pixels[static_cast<size_t>(y) * 64]);
  }

  worker.Reset();
  EXPECT_FALSE(worker.hasSession());
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST(stitch_worker_pause_rejects_frames_and_resume_continues) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(48, 800);
  xcap::StitchWorker worker;
  ASSERT_TRUE(worker.Start(dir, xcap::StitchConfig{}, CropRows(tall, 0, 280)));

  worker.Pause();
  EXPECT_FALSE(worker.running());
  EXPECT_TRUE(worker.hasSession());  // 数据保留，可续拼
  EXPECT_FALSE(worker.EnqueueFrame(CropRows(tall, 30, 280)));

  ASSERT_TRUE(worker.Resume());
  EXPECT_TRUE(worker.EnqueueFrame(CropRows(tall, 30, 280)));
  worker.WaitIdle();
  EXPECT_EQ(310, worker.stats().totalHeight);
  EXPECT_EQ(2, worker.stats().frameCount);

  worker.Reset();
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST(stitch_worker_reset_while_frame_in_flight_does_not_leak) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(48, 800);
  xcap::StitchWorker worker;
  ASSERT_TRUE(worker.Start(dir, xcap::StitchConfig{}, CropRows(tall, 0, 280)));
  ASSERT_TRUE(worker.EnqueueFrame(CropRows(tall, 30, 280)));

  // 不等结果直接重置：线程要在析构前停下，临时分片不能留在磁盘上
  worker.Reset();
  EXPECT_FALSE(worker.hasSession());
  EXPECT_FALSE(worker.running());
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}
