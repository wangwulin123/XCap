// 长截图帧缓冲（T2.2）：内存追加 + 超 15000px 分片落盘 + 会话结束清理
// 纯 C++（std::filesystem），不依赖 Windows API。
#include "FrameBuffer.h"
#include "TestRunner.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <vector>

namespace {

std::filesystem::path MakeTempDir(const char* name) {
  static int counter = 0;
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  std::filesystem::path dir = std::filesystem::temp_directory_path() /
                              (std::string("xcap_frame_test_") + name + "_" +
                               std::to_string(stamp) + "_" + std::to_string(++counter));
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  std::filesystem::create_directories(dir, ec);
  return dir;
}

// 生成一帧：第 row 行的像素值＝base + 行号
std::vector<uint32_t> MakeRows(int width, int height, uint32_t base) {
  std::vector<uint32_t> pixels(static_cast<size_t>(width) * height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      pixels[static_cast<size_t>(y) * width + x] = base + static_cast<uint32_t>(y);
    }
  }
  return pixels;
}

}  // namespace

TEST(frame_buffer_appends_frames_and_counts_height) {
  const std::filesystem::path dir = MakeTempDir("append");
  {
    xcap::FrameBuffer buffer(4, dir);
    EXPECT_EQ(4, buffer.width());
    EXPECT_EQ(0, buffer.totalHeight());

    const auto first = MakeRows(4, 100, 1000);
    const auto second = MakeRows(4, 50, 2000);
    const auto third = MakeRows(4, 25, 3000);
    EXPECT_TRUE(buffer.AppendFrame(first.data(), 100));
    EXPECT_TRUE(buffer.AppendFrame(second.data(), 50));
    EXPECT_TRUE(buffer.AppendFrame(third.data(), 25));
    EXPECT_EQ(175, buffer.totalHeight());
    EXPECT_FALSE(buffer.spilled());
    EXPECT_EQ(0, buffer.chunkCount());

    const std::vector<uint32_t> all = buffer.Materialize();
    ASSERT_EQ(static_cast<size_t>(4 * 175), all.size());
    // 三帧按顺序拼接，逐行首像素校验
    EXPECT_EQ(1000u, all[0]);
    EXPECT_EQ(1000u + 99u, all[static_cast<size_t>(4 * 99)]);
    EXPECT_EQ(2000u, all[static_cast<size_t>(4 * 100)]);
    EXPECT_EQ(3000u, all[static_cast<size_t>(4 * 150)]);
  }
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST(frame_buffer_spills_to_chunks_beyond_15000px) {
  const std::filesystem::path dir = MakeTempDir("spill");
  {
    xcap::FrameBuffer buffer(4, dir);
    // 三帧各 6000 行：合计 18000 行 > 15000 → 触发分片
    for (int frame = 0; frame < 3; ++frame) {
      const auto rows = MakeRows(4, 6000, static_cast<uint32_t>(frame) * 100000u);
      EXPECT_TRUE(buffer.AppendFrame(rows.data(), 6000));
    }
    EXPECT_EQ(18000, buffer.totalHeight());
    EXPECT_TRUE(buffer.spilled());
    // 15000 之前留在内存，之后按 2048 行一片落盘：3000 行 → 2 片
    EXPECT_TRUE(buffer.chunkCount() >= 1);

    const std::vector<uint32_t> all = buffer.Materialize();
    ASSERT_EQ(static_cast<size_t>(4 * 18000), all.size());
    // 落盘与内存的接缝处逐行校验（15000 行附近）
    for (int y = 14990; y < 15010; ++y) {
      const uint32_t expected =
          (y < 6000 ? 0u : (y < 12000 ? 100000u : 200000u)) + static_cast<uint32_t>(y % 6000);
      EXPECT_EQ(expected, all[static_cast<size_t>(y) * 4]);
    }
  }
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST(frame_buffer_clear_removes_chunks) {
  const std::filesystem::path dir = MakeTempDir("clear");
  {
    xcap::FrameBuffer buffer(2, dir);
    const auto rows = MakeRows(2, 16000, 1);
    EXPECT_TRUE(buffer.AppendFrame(rows.data(), 16000));
    EXPECT_TRUE(buffer.spilled());
    buffer.Clear();
    EXPECT_EQ(0, buffer.totalHeight());
    EXPECT_EQ(0, buffer.chunkCount());
    EXPECT_TRUE(buffer.Materialize().empty());
    // 分片文件已删除，目录还在（由调用方决定何时删目录）
    int files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
      if (entry.is_regular_file()) {
        ++files;
      }
    }
    EXPECT_EQ(0, files);
  }
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

// 头部插入（C-70）：向上滚动时新内容出现在最上方，帧缓冲必须支持在头部插入而不打乱顺序
TEST(frame_buffer_prepends_rows_at_head) {
  const std::filesystem::path dir = MakeTempDir("prepend");
  {
    xcap::FrameBuffer buffer(4, dir);
    const auto body = MakeRows(4, 120, 1000);
    EXPECT_TRUE(buffer.AppendFrame(body.data(), 120));
    const auto head = MakeRows(4, 30, 5000);
    EXPECT_TRUE(buffer.PrependFrame(head.data(), 30));
    EXPECT_EQ(150, buffer.totalHeight());

    const std::vector<uint32_t> all = buffer.Materialize();
    ASSERT_EQ(static_cast<size_t>(4 * 150), all.size());
    EXPECT_EQ(5000u, all[0]);                                  // 插入块的第一行成为第 0 行
    EXPECT_EQ(5029u, all[static_cast<size_t>(4 * 29)]);        // 插入块最后一行
    EXPECT_EQ(1000u, all[static_cast<size_t>(4 * 30)]);        // 原首行被整体后移 30 行
    EXPECT_EQ(1119u, all[static_cast<size_t>(4 * 149)]);

    // 跨插入边界按行读：第 25 行是 5025，第 30 行（原缓冲第 0 行）是 1000
    std::vector<uint32_t> rows;
    EXPECT_TRUE(buffer.ReadRows(25, 10, &rows));
    ASSERT_EQ(static_cast<size_t>(4 * 10), rows.size());
    EXPECT_EQ(5025u, rows[0]);
    EXPECT_EQ(1000u, rows[static_cast<size_t>(4 * 5)]);
  }
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

// 已经分片落盘后再插头部：分片文件与内存块的接缝仍要按行连续
TEST(frame_buffer_prepend_keeps_order_after_spill) {
  const std::filesystem::path dir = MakeTempDir("prepend_spill");
  {
    xcap::FrameBuffer buffer(2, dir);
    const auto body = MakeRows(2, 16000, 1000);
    EXPECT_TRUE(buffer.AppendFrame(body.data(), 16000));
    EXPECT_TRUE(buffer.spilled());

    const auto head = MakeRows(2, 300, 90000);
    EXPECT_TRUE(buffer.PrependFrame(head.data(), 300));
    EXPECT_EQ(16300, buffer.totalHeight());

    const std::vector<uint32_t> all = buffer.Materialize();
    ASSERT_EQ(static_cast<size_t>(2 * 16300), all.size());
    for (int y = 0; y < 300; ++y) {
      EXPECT_EQ(90000u + static_cast<uint32_t>(y), all[static_cast<size_t>(y) * 2]);
    }
    for (int y = 0; y < 16000; ++y) {
      EXPECT_EQ(1000u + static_cast<uint32_t>(y),
                all[static_cast<size_t>(300 + y) * 2]);
    }
  }
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

// 没有临时目录时只允许内存缓冲：头部插入同样受 15000 行上限约束
TEST(frame_buffer_prepend_respects_memory_cap_without_temp_dir) {
  xcap::FrameBuffer buffer(4);
  const auto body = MakeRows(4, 14950, 1);
  EXPECT_TRUE(buffer.AppendFrame(body.data(), 14950));
  const auto extra = MakeRows(4, 51, 2);
  EXPECT_FALSE(buffer.PrependFrame(extra.data(), 51));
  EXPECT_EQ(14950, buffer.totalHeight());
  EXPECT_TRUE(buffer.PrependFrame(extra.data(), 50));
  EXPECT_EQ(15000, buffer.totalHeight());
}

TEST(frame_buffer_sweeps_stale_session_dirs) {
  const std::filesystem::path root = MakeTempDir("sweep_root");
  const std::filesystem::path stale = root / "cap_999_1";
  std::error_code ec;
  std::filesystem::create_directories(stale, ec);
  {
    std::ofstream file(stale / "chunk_0.raw", std::ios::binary);
    const char data[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    file.write(data, sizeof(data));
  }
  const std::filesystem::path keep = root / "not_a_session";
  std::filesystem::create_directories(keep, ec);

  xcap::SweepStaleFrameDirs(root);
  EXPECT_FALSE(std::filesystem::exists(stale));
  EXPECT_TRUE(std::filesystem::exists(keep));
  std::filesystem::remove_all(root, ec);
}
