// 超长图压力（T4.3b）：20000px 以上长图不 OOM，超内存阈值后按 2048 行分片落盘、能完整读回。
// 像素用行号编码，读回后逐行校验，任何缺行/重复行都会失败。
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "FrameBuffer.h"
#include "TestRunner.h"

namespace {

uint32_t RowPixel(int row, int x) {
  return (0xFFu << 24) | ((static_cast<uint32_t>(row) & 0xFFFFu) << 8) |
         static_cast<uint32_t>(x & 0xFF);
}

}  // namespace

TEST(longshot_stress_20000px_spills_and_reads_back) {
  wchar_t tempPath[MAX_PATH] = {};
  ::GetTempPathW(MAX_PATH, tempPath);
  const std::filesystem::path dir =
      std::filesystem::path(tempPath) / ("xcap_stress_" + std::to_string(::GetTickCount64()));
  std::error_code ec;

  constexpr int kWidth = 320;
  constexpr int kFrameRows = 200;
  constexpr int kTotalRows = 20400;
  xcap::FrameBuffer buffer(kWidth, dir);
  ASSERT_TRUE(std::filesystem::exists(dir, ec));

  const auto start = std::chrono::steady_clock::now();
  std::vector<uint32_t> frame(static_cast<size_t>(kWidth) * kFrameRows);
  int row = 0;
  while (row < kTotalRows) {
    const int rows = std::min(kFrameRows, kTotalRows - row);
    for (int y = 0; y < rows; ++y) {
      for (int x = 0; x < kWidth; ++x) {
        frame[static_cast<size_t>(y) * kWidth + x] = RowPixel(row + y, x);
      }
    }
    ASSERT_TRUE(buffer.AppendFrame(frame.data(), rows));
    row += rows;
  }
  const double appendMs =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  std::printf("    追加 %d 行耗时 %.1f ms，内存分片 %d 个\n", buffer.totalHeight(), appendMs,
              buffer.chunkCount());
  EXPECT_EQ(kTotalRows, buffer.totalHeight());
  // 超过 15000 行必须已经落盘
  EXPECT_TRUE(buffer.spilled());

  const std::vector<uint32_t> all = buffer.Materialize();
  ASSERT_EQ(static_cast<size_t>(kWidth) * kTotalRows, all.size());
  int mismatches = 0;
  for (int y = 0; y < kTotalRows; ++y) {
    for (int x = 0; x < kWidth; ++x) {
      if (all[static_cast<size_t>(y) * kWidth + x] != RowPixel(y, x)) {
        ++mismatches;
      }
    }
  }
  std::printf("    读回 %zu 像素，差异 %d\n", all.size(), mismatches);
  EXPECT_EQ(0, mismatches);

  buffer.Clear();
  std::filesystem::remove_all(dir, ec);
  EXPECT_TRUE(!std::filesystem::exists(dir, ec));
}
