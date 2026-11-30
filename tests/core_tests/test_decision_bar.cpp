// 决策条渲染：实测尺寸、三档摆位与像素取样（实施计划 T1.5b）
// 位置断言一律对照 LayoutArbiter::Solve 的输出，避免测试自己发明摆法。
#include "TestRunner.h"
#include "capture/MonitorManager.h"
#include "ui/DecisionBar.h"

#include <windows.h>

#include <cmath>
#include <string>

namespace {

// 按值返回：EnumerateMonitors() 的临时 vector 不能只留元素引用
xcap::MonitorInfo PrimaryMonitor() { return xcap::EnumerateMonitors().front(); }

uint32_t DpiOf(const xcap::MonitorInfo& monitor) { return static_cast<uint32_t>(monitor.scale * 96.f + 0.5f); }

// 卡片内 DIP 坐标 → 分层窗表面像素（分层窗无法 BitBlt 回读，测试直接读提交前的 DIB）
// 表面比卡片高出一条气泡带，所以要先补上卡片相对窗口的偏移
uint32_t CardPixel(const xcap::DecisionBar& bar, const xcap::MonitorInfo& monitor, float dipX,
                   float dipY) {
  const uint32_t dpi = DpiOf(monitor);
  const int x = (bar.physicalRect().x - bar.windowRect().x) + xcap::tok::RoundToPx(dipX, dpi);
  const int y = (bar.physicalRect().y - bar.windowRect().y) + xcap::tok::RoundToPx(dipY, dpi);
  const int clampedX = x < 0 ? 0 : (x >= bar.surfaceWidthForTest() ? bar.surfaceWidthForTest() - 1 : x);
  const int clampedY = y < 0 ? 0 : (y >= bar.surfaceHeightForTest() ? bar.surfaceHeightForTest() - 1 : y);
  return bar.surfaceBitsForTest()[static_cast<size_t>(clampedY) *
                                      static_cast<size_t>(bar.surfaceWidthForTest()) +
                                  static_cast<size_t>(clampedX)];
}

int Alpha(uint32_t pixel) { return static_cast<int>((pixel >> 24) & 0xFF); }
int Red(uint32_t pixel) { return static_cast<int>((pixel >> 16) & 0xFF); }
int Green(uint32_t pixel) { return static_cast<int>((pixel >> 8) & 0xFF); }
int Blue(uint32_t pixel) { return static_cast<int>(pixel & 0xFF); }

// 与 DecisionBar::Show 内部一致的仲裁输入，用来独立复算期望位置
xcap::LayoutOutput SolveFor(const xcap::MonitorInfo& monitor, const xcap::Rect& selection,
                            float barWidthDip, float barHeightDip) {
  const xcap::RectF selDip = xcap::PhysicalToDip(selection, monitor);
  const xcap::RectF workDip = xcap::PhysicalToDip(monitor.physicalWork, monitor);
  xcap::LayoutInput in;
  in.sel = xcap::RectD{selDip.x, selDip.y, selDip.w, selDip.h};
  in.workArea = xcap::RectD{workDip.x, workDip.y, workDip.w, workDip.h};
  in.decisionBar = xcap::SizeD{barWidthDip, barHeightDip};
  return xcap::Solve(in);
}

}  // namespace

TEST(decision_bar_layout_follows_prototype_metrics) {
  const xcap::DecisionBarLayout layout = xcap::SolveDecisionBarLayout(60.f);

  // 宽 = 内边距 5×2 + 元信息(8+60+10) + 间距2 + 分隔线(2+1+4) + 间距2
  //      + 34 + 2 + 34 + 2 + 34 + 2 + 主键 38
  EXPECT_NEAR(245.0, layout.width, 0.01);
  EXPECT_NEAR(xcap::tok::kDecisionH, layout.height, 0.01);
  EXPECT_NEAR(5.0, layout.metaX, 0.01);
  EXPECT_NEAR(78.0, layout.metaWidth, 0.01);
  EXPECT_NEAR(87.0, layout.dividerX, 0.01);

  EXPECT_NEAR(94.0, layout.buttons[0].x, 0.01);
  EXPECT_NEAR(130.0, layout.buttons[1].x, 0.01);
  EXPECT_NEAR(166.0, layout.buttons[2].x, 0.01);
  EXPECT_NEAR(202.0, layout.buttons[3].x, 0.01);
  EXPECT_NEAR(34.0, layout.buttons[0].w, 0.01);
  EXPECT_NEAR(34.0, layout.buttons[1].w, 0.01);
  EXPECT_NEAR(34.0, layout.buttons[2].w, 0.01);
  EXPECT_NEAR(xcap::tok::kDecisionPrimaryW, layout.buttons[3].w, 0.01);
  // 主键右边缘＝卡片右边缘 - 内边距
  EXPECT_NEAR(layout.width - xcap::tok::kDecisionPadX,
              layout.buttons[3].x + layout.buttons[3].w, 0.01);
  // 键高 34 在 44 的卡片里上下各留 5
  EXPECT_NEAR(5.0, layout.buttons[0].y, 0.01);
  EXPECT_NEAR(34.0, layout.buttons[0].h, 0.01);
}

TEST(decision_bar_width_tracks_meta_text) {
  const xcap::DecisionBarLayout narrow = xcap::SolveDecisionBarLayout(20.f);
  const xcap::DecisionBarLayout wide = xcap::SolveDecisionBarLayout(110.f);
  EXPECT_NEAR(90.0, wide.width - narrow.width, 0.01);
}

TEST(decision_bar_places_below_selection_with_8px_gap) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());
  xcap::DecisionBar bar;
  ASSERT_TRUE(bar.Create(::GetModuleHandleW(nullptr), &renderer));

  const xcap::MonitorInfo monitor = PrimaryMonitor();
  const uint32_t dpi = DpiOf(monitor);
  const xcap::Rect work = monitor.physicalWork;
  const xcap::Rect selection{work.x + 200, work.y + 160, 500, 320};
  bar.Show(monitor, selection, L"500 × 320");
  ASSERT_TRUE(bar.IsVisible());

  const xcap::LayoutOutput expected = SolveFor(monitor, selection, bar.widthDip(), bar.heightDip());
  const xcap::Rect card = bar.physicalRect();
  std::printf("    卡片 %d,%d %dx%d（期望 place=Below）\n", card.x, card.y, card.w, card.h);

  EXPECT_TRUE(bar.place() == xcap::LayoutOutput::DBPlace::Below);
  EXPECT_TRUE(expected.dbPlace == xcap::LayoutOutput::DBPlace::Below);

  const xcap::Point topLeft = xcap::DipToPhysical(
      xcap::PointF{static_cast<float>(expected.decisionPos.x), static_cast<float>(expected.decisionPos.y)},
      monitor);
  EXPECT_TRUE(std::abs(card.x - topLeft.x) <= 1);
  EXPECT_TRUE(std::abs(card.y - topLeft.y) <= 1);
  // 距选区下边 8 DIP
  EXPECT_TRUE(std::abs(card.y - (selection.Bottom() + xcap::tok::RoundToPx(8.f, dpi))) <= 1);
  // 高 44、宽为实测内容宽
  EXPECT_EQ(xcap::tok::RoundToPx(xcap::tok::kDecisionH, dpi), card.h);
  EXPECT_TRUE(std::abs(card.w - xcap::tok::RoundToPx(bar.widthDip(), dpi)) <= 1);
  // 主键实心蓝、宽 38
  EXPECT_NEAR(xcap::tok::kDecisionPrimaryW, bar.layout().buttons[3].w, 0.01);

  // 像素：卡片顶边内侧是 94% 的深色卡底
  const uint32_t background = CardPixel(bar, monitor, bar.widthDip() / 2.f, 2.f);
  std::printf("    卡底 A=%d R=%d G=%d B=%d\n", Alpha(background), Red(background), Green(background),
              Blue(background));
  EXPECT_TRUE(Alpha(background) >= 235);
  EXPECT_TRUE(Red(background) < 40 && Green(background) < 40 && Blue(background) < 60);

  // 像素：主键左下角是品牌蓝（避开中间的白色图标）
  const uint32_t primary = CardPixel(bar, monitor, bar.layout().buttons[3].x + 4.f, 5.f + 17.f);
  std::printf("    主键 R=%d G=%d B=%d\n", Red(primary), Green(primary), Blue(primary));
  EXPECT_TRUE(Blue(primary) > 200);
  EXPECT_TRUE(Blue(primary) - Red(primary) > 150);

  // 像素：取消键中心落在 × 的交叉点上，说明 18px 图标确实画在 34px 键内
  const uint32_t cancelIcon = CardPixel(bar, monitor, bar.layout().buttons[2].x + 17.f, 5.f + 17.f);
  EXPECT_TRUE(Red(cancelIcon) > 180 && Green(cancelIcon) > 180);

  bar.Hide();
  EXPECT_FALSE(bar.IsVisible());
}

TEST(decision_bar_flips_above_when_bottom_is_tight) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());
  xcap::DecisionBar bar;
  ASSERT_TRUE(bar.Create(::GetModuleHandleW(nullptr), &renderer));

  const xcap::MonitorInfo monitor = PrimaryMonitor();
  const uint32_t dpi = DpiOf(monitor);
  const xcap::Rect work = monitor.physicalWork;
  // 选区下边贴住工作区底部：下方放不下 → 翻到选区上方
  const xcap::Rect selection{work.x + 300, work.Bottom() - 280, 520, 280};
  bar.Show(monitor, selection, L"520 × 280");

  const xcap::LayoutOutput expected = SolveFor(monitor, selection, bar.widthDip(), bar.heightDip());
  EXPECT_TRUE(expected.dbPlace == xcap::LayoutOutput::DBPlace::Above);
  EXPECT_TRUE(bar.place() == xcap::LayoutOutput::DBPlace::Above);

  const xcap::Rect card = bar.physicalRect();
  std::printf("    上方模式卡片 y=%d 选区顶=%d\n", card.y, selection.y);
  EXPECT_TRUE(std::abs(card.Bottom() - (selection.y - xcap::tok::RoundToPx(8.f, dpi))) <= 1);

  bar.Hide();
}

TEST(decision_bar_insets_inside_full_selection) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());
  xcap::DecisionBar bar;
  ASSERT_TRUE(bar.Create(::GetModuleHandleW(nullptr), &renderer));

  const xcap::MonitorInfo monitor = PrimaryMonitor();
  const uint32_t dpi = DpiOf(monitor);
  const xcap::Rect work = monitor.physicalWork;
  // 选区几乎等于整个工作区：上下都放不下 → 内嵌右下并内缩 10
  const xcap::Rect selection{work.x, work.y, work.w - 2, work.h - 2};
  bar.Show(monitor, selection, L"1920 × 1080");

  const xcap::LayoutOutput expected = SolveFor(monitor, selection, bar.widthDip(), bar.heightDip());
  EXPECT_TRUE(expected.dbPlace == xcap::LayoutOutput::DBPlace::Inside);
  EXPECT_TRUE(bar.place() == xcap::LayoutOutput::DBPlace::Inside);

  const xcap::Rect card = bar.physicalRect();
  const int inset = xcap::tok::RoundToPx(xcap::tok::kDecisionInset, dpi);
  std::printf("    内嵌卡片 %d,%d %dx%d\n", card.x, card.y, card.w, card.h);
  // 不压选区右下 10px
  EXPECT_TRUE(card.Right() <= selection.Right() - inset + 1);
  EXPECT_TRUE(card.Bottom() <= selection.Bottom() - inset + 1);
  // 仍完整落在选区内
  EXPECT_TRUE(card.x >= selection.x);
  EXPECT_TRUE(card.y >= selection.y);

  bar.Hide();
}
