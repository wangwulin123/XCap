// 像素回归（T4.2）：150% 下 1px 参考线逐像素不减采样；跨屏拼接缝两侧各 3 行/列不重复不缺失。
// 几何口径是物理像素：本文件故意用奇数坐标，任何多余的 DPI 换算或平滑都会让断言失败。
#include <cstdint>
#include <string>

#include "PixelComposer.h"
#include "TestRunner.h"

using xcap::Bitmap;
using xcap::Rect;
using xcap::ScreenFrame;

namespace {

uint32_t PixelAt(const Bitmap& bitmap, int x, int y) {
  return bitmap.pixels[static_cast<size_t>(y) * static_cast<size_t>(bitmap.width) +
                       static_cast<size_t>(x)];
}

Bitmap MakeChecker(int width, int height) {
  Bitmap bitmap;
  bitmap.width = width;
  bitmap.height = height;
  bitmap.pixels.resize(static_cast<size_t>(width) * height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const uint32_t v = ((x / 3 + y / 3) % 2) ? 0xFF202830u : 0xFFD8DEE8u;
      bitmap.pixels[static_cast<size_t>(y) * width + x] = v;
    }
  }
  return bitmap;
}

// 每行用不同值编码，跨屏拼接时"哪一行来自哪块屏"直接从像素看出，重复行/缺行会被抓到
Bitmap MakeRowTagged(int width, int height, uint32_t tag) {
  Bitmap bitmap;
  bitmap.width = width;
  bitmap.height = height;
  bitmap.pixels.resize(static_cast<size_t>(width) * height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      bitmap.pixels[static_cast<size_t>(y) * width + x] =
          (0xFFu << 24) | (tag << 16) | (static_cast<uint32_t>(y) << 8) | static_cast<uint32_t>(x);
    }
  }
  return bitmap;
}

}  // namespace

TEST(pixel_regression_1px_lines_survive_compose) {
  constexpr int kLineY = 101;
  constexpr int kLineX = 333;
  Bitmap screen = MakeChecker(640, 400);
  for (int x = 0; x < screen.width; ++x) {
    screen.pixels[static_cast<size_t>(kLineY) * screen.width + x] = 0xFFFA3C3Cu;
  }
  for (int y = 0; y < screen.height; ++y) {
    screen.pixels[static_cast<size_t>(y) * screen.width + kLineX] = 0xFF3CFA6Eu;
  }
  const Rect selection{50, 60, 300, 200};

  const auto result =
      xcap::ComposeSingleScreen(ScreenFrame{Rect{0, 0, 640, 400}, screen}, selection);
  ASSERT_TRUE(result.IsOk());
  const Bitmap& out = result.value();
  ASSERT_EQ(selection.w, out.width);
  ASSERT_EQ(selection.h, out.height);

  int mismatches = 0;
  for (int y = 0; y < out.height; ++y) {
    for (int x = 0; x < out.width; ++x) {
      if (PixelAt(out, x, y) != PixelAt(screen, selection.x + x, selection.y + y)) {
        ++mismatches;
      }
    }
  }
  std::printf("    选区 %d×%d 逐像素差异 %d\n", out.width, out.height, mismatches);
  EXPECT_EQ(0, mismatches);

  // 参考线仍然恰好 1px：线上颜色正确，邻居是背景（交叉点归竖线，跳过）
  for (int x = 0; x < out.width; ++x) {
    if (x == kLineX - selection.x) {
      continue;
    }
    EXPECT_EQ(0xFFFA3C3Cu, PixelAt(out, x, kLineY - selection.y));
    EXPECT_TRUE(PixelAt(out, x, kLineY - selection.y - 1) != 0xFFFA3C3Cu);
  }
  for (int y = 0; y < out.height; ++y) {
    if (y == kLineY - selection.y) {
      continue;
    }
    EXPECT_EQ(0xFF3CFA6Eu, PixelAt(out, kLineX - selection.x, y));
    EXPECT_TRUE(PixelAt(out, kLineX - selection.x - 1, y) != 0xFF3CFA6Eu);
  }
}

TEST(pixel_regression_cross_screen_horizontal_seam) {
  const ScreenFrame top{Rect{0, 0, 120, 100}, MakeRowTagged(120, 100, 0x31)};
  const ScreenFrame bottom{Rect{0, 100, 120, 100}, MakeRowTagged(120, 100, 0x32)};
  const Rect selection{0, 40, 120, 120};

  const auto result = xcap::ComposeAcrossScreens({top, bottom}, selection);
  ASSERT_TRUE(result.IsOk());
  const Bitmap& out = result.value();
  ASSERT_EQ(120, out.width);
  ASSERT_EQ(120, out.height);

  const int seamRow = 100 - selection.y;  // 输出里第一行来自下屏
  int mismatches = 0;
  for (int y = 0; y < out.height; ++y) {
    for (int x = 0; x < out.width; ++x) {
      const uint32_t expected =
          y < seamRow ? PixelAt(top.bitmap, x, selection.y + y)
                      : PixelAt(bottom.bitmap, x, selection.y + y - top.physicalRect.h);
      if (PixelAt(out, x, y) != expected) {
        ++mismatches;
      }
    }
  }
  std::printf("    水平缝第 %d 行起来自下屏，逐像素差异 %d\n", seamRow, mismatches);
  EXPECT_EQ(0, mismatches);

  // 缝上下各 3 行：行号严格连续、不重复不缺失
  for (int delta = -3; delta <= 3; ++delta) {
    const int outputRow = seamRow + delta;
    const bool fromTop = delta < 0;
    const uint32_t expected =
        fromTop ? PixelAt(top.bitmap, 0, selection.y + outputRow)
                : PixelAt(bottom.bitmap, 0, selection.y + outputRow - top.physicalRect.h);
    EXPECT_EQ(expected, PixelAt(out, 0, outputRow));
  }
}

TEST(pixel_regression_cross_screen_vertical_seam) {
  const ScreenFrame left{Rect{0, 0, 100, 80}, MakeRowTagged(100, 80, 0x41)};
  const ScreenFrame right{Rect{100, 0, 100, 80}, MakeRowTagged(100, 80, 0x42)};
  const Rect selection{50, 0, 100, 80};

  const auto result = xcap::ComposeAcrossScreens({left, right}, selection);
  ASSERT_TRUE(result.IsOk());
  const Bitmap& out = result.value();
  ASSERT_EQ(100, out.width);
  ASSERT_EQ(80, out.height);

  const int seamCol = 100 - selection.x;  // 输出里第一列来自右屏
  int mismatches = 0;
  for (int y = 0; y < out.height; ++y) {
    for (int x = 0; x < out.width; ++x) {
      const uint32_t expected =
          x < seamCol ? PixelAt(left.bitmap, selection.x + x, y)
                      : PixelAt(right.bitmap, selection.x + x - left.physicalRect.w, y);
      if (PixelAt(out, x, y) != expected) {
        ++mismatches;
      }
    }
  }
  std::printf("    垂直缝第 %d 列起来自右屏，逐像素差异 %d\n", seamCol, mismatches);
  EXPECT_EQ(0, mismatches);

  // 缝左右各 3 列同样严格连续
  for (int delta = -3; delta <= 3; ++delta) {
    const int outputCol = seamCol + delta;
    const bool fromLeft = delta < 0;
    const uint32_t expected =
        fromLeft ? PixelAt(left.bitmap, selection.x + outputCol, 0)
                 : PixelAt(right.bitmap, selection.x + outputCol - left.physicalRect.w, 0);
    EXPECT_EQ(expected, PixelAt(out, outputCol, 0));
  }
}

