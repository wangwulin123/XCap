// P03/P04 决策态像素核对：尺寸元信息 60% 白、分隔线 1×20、卡片底 94% 不透明
// 依据原型 docs/XCap-原型-v2-2026-11-29.html 的 #decisionbar 样式（L344-L406）。
#include "TestRunner.h"
#include "capture/MonitorManager.h"
#include "ui/DecisionBar.h"

#include <windows.h>

#include <cmath>

namespace {

xcap::MonitorInfo PrimaryMonitor() { return xcap::EnumerateMonitors().front(); }

uint32_t DpiOf(const xcap::MonitorInfo& monitor) {
  return static_cast<uint32_t>(monitor.scale * 96.f + 0.5f);
}

// 卡片内 DIP → 分层窗表面像素（表面含气泡带，需补卡片偏移）
uint32_t CardPixel(const xcap::DecisionBar& bar, const xcap::MonitorInfo& monitor, float dipX,
                   float dipY) {
  const uint32_t dpi = DpiOf(monitor);
  const int x = (bar.physicalRect().x - bar.windowRect().x) + xcap::tok::RoundToPx(dipX, dpi);
  const int y = (bar.physicalRect().y - bar.windowRect().y) + xcap::tok::RoundToPx(dipY, dpi);
  const int sx = x < 0 ? 0 : (x >= bar.surfaceWidthForTest() ? bar.surfaceWidthForTest() - 1 : x);
  const int sy = y < 0 ? 0 : (y >= bar.surfaceHeightForTest() ? bar.surfaceHeightForTest() - 1 : y);
  return bar.surfaceBitsForTest()[static_cast<size_t>(sy) *
                                      static_cast<size_t>(bar.surfaceWidthForTest()) +
                                  static_cast<size_t>(sx)];
}

int Alpha(uint32_t pixel) { return static_cast<int>((pixel >> 24) & 0xFF); }
int Red(uint32_t pixel) { return static_cast<int>((pixel >> 16) & 0xFF); }

}  // namespace

TEST(visual_p04_card_background_is_94_percent) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());
  xcap::DecisionBar bar;
  ASSERT_TRUE(bar.Create(::GetModuleHandleW(nullptr), &renderer));

  const xcap::MonitorInfo monitor = PrimaryMonitor();
  const uint32_t dpi = DpiOf(monitor);
  const xcap::Rect work = monitor.physicalWork;
  bar.Show(monitor, xcap::Rect{work.x + 200, work.y + 160, 500, 320}, L"500 × 320");

  // 卡片顶部中间、避开门圆角与文字：这里只有卡片底色
  const float probeX = bar.layout().width / 2.f;
  const uint32_t pixel = CardPixel(bar, monitor, probeX, 3.f);
  std::printf("    卡片底 A=%d R=%d（%.1f DIP）\n", Alpha(pixel), Red(pixel),
              static_cast<double>(probeX));
  // 0.94 不透明度 → alpha 240；预乘后 R = 12 × 0.94 ≈ 11
  EXPECT_TRUE(std::abs(Alpha(pixel) - 240) <= 4);
  EXPECT_TRUE(std::abs(Red(pixel) - 11) <= 4);
  (void)dpi;
}

TEST(visual_p04_meta_text_is_60_percent_white) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());
  xcap::DecisionBar bar;
  ASSERT_TRUE(bar.Create(::GetModuleHandleW(nullptr), &renderer));

  const xcap::MonitorInfo monitor = PrimaryMonitor();
  const xcap::Rect work = monitor.physicalWork;
  bar.Show(monitor, xcap::Rect{work.x + 200, work.y + 160, 500, 320}, L"500 × 320");
  const xcap::DecisionBarLayout& layout = bar.layout();

  int metaMax = 0;
  for (float x = layout.metaX; x <= layout.metaX + layout.metaWidth; x += 0.5f) {
    for (float y = 8.f; y <= 36.f; y += 0.5f) {
      const int r = Red(CardPixel(bar, monitor, x, y));
      if (r > metaMax) {
        metaMax = r;
      }
    }
  }

  int buttonMax = 0;
  const xcap::DecisionButtonRect& save = layout.buttons[1];
  for (float x = save.x; x <= save.x + save.w; x += 0.5f) {
    for (float y = save.y; y <= save.y + save.h; y += 0.5f) {
      const int r = Red(CardPixel(bar, monitor, x, y));
      if (r > buttonMax) {
        buttonMax = r;
      }
    }
  }

  // 元信息白 60% 叠在卡底上 ≈ 158；按钮文字是接近纯白（≥200）
  std::printf("    元信息最亮 R=%d，按钮文字最亮 R=%d\n", metaMax, buttonMax);
  EXPECT_TRUE(metaMax >= 130 && metaMax <= 190);
  EXPECT_TRUE(buttonMax - metaMax >= 30);
}

TEST(visual_p04_divider_is_one_by_twenty_dip) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());
  xcap::DecisionBar bar;
  ASSERT_TRUE(bar.Create(::GetModuleHandleW(nullptr), &renderer));

  const xcap::MonitorInfo monitor = PrimaryMonitor();
  const uint32_t dpi = DpiOf(monitor);
  const xcap::Rect work = monitor.physicalWork;
  bar.Show(monitor, xcap::Rect{work.x + 200, work.y + 160, 500, 320}, L"500 × 320");
  const xcap::DecisionBarLayout& layout = bar.layout();

  // 逐像素扫竖列：分隔线 1 DIP 宽、20 DIP 高、白 13%（叠卡底 ≈ R 43）
  const int cardTop = bar.physicalRect().y - bar.windowRect().y;
  const int cardHeightPx = xcap::tok::RoundToPx(layout.height, dpi);
  const int dividerCol = (bar.physicalRect().x - bar.windowRect().x) +
                         xcap::tok::RoundToPx(layout.dividerX, dpi);
  int bestRows = 0;
  int bestColumn = -1;
  for (int dx = -2; dx <= 2; ++dx) {
    const int x = dividerCol + dx;
    if (x < 0 || x >= bar.surfaceWidthForTest()) {
      continue;
    }
    int rows = 0;
    for (int y = cardTop + 2; y < cardTop + cardHeightPx - 2; ++y) {
      const uint32_t pixel =
          bar.surfaceBitsForTest()[static_cast<size_t>(y) * static_cast<size_t>(bar.surfaceWidthForTest()) +
                                   static_cast<size_t>(x)];
      if (Red(pixel) >= 30) {
        ++rows;
      }
    }
    if (rows > bestRows) {
      bestRows = rows;
      bestColumn = dx;
    }
  }

  const int expectedRows = xcap::tok::RoundToPx(20.f, dpi);
  std::printf("    分隔线亮像素 %d（列偏移 %d，期望 %d）\n", bestRows, bestColumn, expectedRows);
  EXPECT_TRUE(std::abs(bestRows - expectedRows) <= 2);

  // 分隔线两侧各 3 DIP 处只有卡底（R≈11）
  EXPECT_TRUE(Red(CardPixel(bar, monitor, layout.dividerX - 3.f, layout.height / 2.f)) < 30);
  EXPECT_TRUE(Red(CardPixel(bar, monitor, layout.dividerX + 3.f, layout.height / 2.f)) < 30);
}
