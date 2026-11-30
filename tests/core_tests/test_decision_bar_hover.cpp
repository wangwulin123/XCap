// 决策条的命中区、悬停高亮与气泡朝向（实施计划 T1.5c）
#include "TestRunner.h"
#include "capture/MonitorManager.h"
#include "ui/DecisionBar.h"

#include <windows.h>

#include <cmath>
#include <string>

namespace {

int Alpha(uint32_t pixel) { return static_cast<int>((pixel >> 24) & 0xFF); }
int Red(uint32_t pixel) { return static_cast<int>((pixel >> 16) & 0xFF); }
int Green(uint32_t pixel) { return static_cast<int>((pixel >> 8) & 0xFF); }
int Blue(uint32_t pixel) { return static_cast<int>(pixel & 0xFF); }
int Brightness(uint32_t pixel) { return Red(pixel) + Green(pixel) + Blue(pixel); }

// 一条可见的决策条 + 它的分层窗表面像素（分层窗无法 BitBlt 回读，只能取提交前的 DIB）
struct Fixture {
  xcap::D2DRenderer renderer;
  xcap::DecisionBar bar;
  xcap::MonitorInfo monitor;

  bool Init() {
    if (!renderer.Initialize()) {
      return false;
    }
    if (!bar.Create(::GetModuleHandleW(nullptr), &renderer)) {
      return false;
    }
    monitor = xcap::EnumerateMonitors().front();
    return true;
  }

  uint32_t dpi() const { return static_cast<uint32_t>(monitor.scale * 96.f + 0.5f); }
  int Px(float dip) const { return xcap::tok::RoundToPx(dip, dpi()); }

  uint32_t AtSurface(int sx, int sy) const {
    if (sx < 0 || sy < 0 || sx >= bar.surfaceWidthForTest() || sy >= bar.surfaceHeightForTest()) {
      return 0;
    }
    return bar.surfaceBitsForTest()[static_cast<size_t>(sy) *
                                        static_cast<size_t>(bar.surfaceWidthForTest()) +
                                    static_cast<size_t>(sx)];
  }

  // 虚拟桌面物理坐标 → 表面像素
  uint32_t AtPhysical(int x, int y) const {
    return AtSurface(x - bar.windowRect().x, y - bar.windowRect().y);
  }

  // 卡片内某点的物理坐标
  int CardX(float dipX) const { return bar.physicalRect().x + Px(dipX); }
  int CardY(float dipY) const { return bar.physicalRect().y + Px(dipY); }
};

// 三档摆位各自的选区：下方放得下 / 贴底只能放上方 / 几乎整屏只能内嵌
xcap::Rect SelectionFor(xcap::LayoutOutput::DBPlace place, const xcap::Rect& work) {
  switch (place) {
    case xcap::LayoutOutput::DBPlace::Below:
      return xcap::Rect{work.x + 240, work.y + 180, 520, 300};
    case xcap::LayoutOutput::DBPlace::Above:
      return xcap::Rect{work.x + 240, work.Bottom() - 280, 520, 280};
    case xcap::LayoutOutput::DBPlace::Inside:
      break;
  }
  return xcap::Rect{work.x, work.y, work.w - 2, work.h - 2};
}

}  // namespace

TEST(decision_bar_hit_test_maps_buttons) {
  Fixture fixture;
  ASSERT_TRUE(fixture.Init());
  const xcap::Rect selection = SelectionFor(xcap::LayoutOutput::DBPlace::Below, fixture.monitor.physicalWork);
  fixture.bar.Show(fixture.monitor, selection, L"520 × 300");
  ASSERT_TRUE(fixture.bar.IsVisible());

  for (int i = 0; i < xcap::kDecisionButtonCount; ++i) {
    const xcap::DecisionButtonRect& rect = fixture.bar.layout().buttons[i];
    const xcap::Point center{fixture.CardX(rect.x + rect.w / 2.f), fixture.CardY(rect.y + rect.h / 2.f)};
    std::printf("    按钮 %d 命中 %d\n", i, fixture.bar.HitTest(center));
    EXPECT_EQ(i, fixture.bar.HitTest(center));
  }

  // 尺寸元信息与内边距不算按钮
  EXPECT_EQ(-1, fixture.bar.HitTest(xcap::Point{fixture.CardX(30.f), fixture.CardY(22.f)}));
  // 条外
  EXPECT_EQ(-1, fixture.bar.HitTest(
                    xcap::Point{fixture.bar.physicalRect().x - 6, fixture.bar.physicalRect().y + 10}));

  fixture.bar.Hide();
  EXPECT_EQ(-1, fixture.bar.HitTest(
                    xcap::Point{fixture.CardX(30.f), fixture.CardY(22.f)}));
}

TEST(decision_bar_hover_highlights_button) {
  Fixture fixture;
  ASSERT_TRUE(fixture.Init());
  const xcap::Rect selection = SelectionFor(xcap::LayoutOutput::DBPlace::Below, fixture.monitor.physicalWork);
  fixture.bar.Show(fixture.monitor, selection, L"520 × 300");
  ASSERT_TRUE(fixture.bar.IsVisible());

  // 保存键左下角（避开 18px 图标）
  const xcap::DecisionButtonRect& save = fixture.bar.layout().buttons[1];
  const xcap::Point probe{fixture.CardX(save.x + 4.f), fixture.CardY(save.y + 4.f)};
  const uint32_t before = fixture.AtPhysical(probe.x, probe.y);

  fixture.bar.SetHoverIndexForTest(1);
  EXPECT_EQ(1, fixture.bar.hoverIndex());
  const uint32_t after = fixture.AtPhysical(probe.x, probe.y);
  std::printf("    hover 前亮度 %d → 后 %d\n", Brightness(before), Brightness(after));
  EXPECT_TRUE(Brightness(after) > Brightness(before) + 20);

  // 移开后恢复
  fixture.bar.SetHoverIndexForTest(-1);
  const uint32_t restored = fixture.AtPhysical(probe.x, probe.y);
  EXPECT_EQ(Brightness(before), Brightness(restored));

  fixture.bar.Hide();
}

TEST(decision_bar_bubble_text_includes_shortcut) {
  // 原型键帽写作 <i>Ctrl S</i>（L1079），纯文本渲染保持空格写法
  EXPECT_TRUE(xcap::DecisionActionBubbleText(xcap::DecisionAction::Save) == L"保存 Ctrl S");
  EXPECT_TRUE(xcap::DecisionActionBubbleText(xcap::DecisionAction::Cancel) == L"取消 Esc");
  EXPECT_TRUE(xcap::DecisionActionBubbleText(xcap::DecisionAction::Confirm) == L"确认 Enter");
  // 长截图没有键位：只显示名称
  EXPECT_TRUE(xcap::DecisionActionBubbleText(xcap::DecisionAction::LongShot) == L"长截图");
}

TEST(decision_bar_bubble_flips_with_place) {
  // 三处气泡：条在选区下方/内嵌 → 气泡在按钮上方；条在选区上方 → 气泡翻到按钮下方
  const xcap::LayoutOutput::DBPlace places[3] = {xcap::LayoutOutput::DBPlace::Below,
                                                 xcap::LayoutOutput::DBPlace::Above,
                                                 xcap::LayoutOutput::DBPlace::Inside};
  for (xcap::LayoutOutput::DBPlace place : places) {
    Fixture fixture;
    ASSERT_TRUE(fixture.Init());
    const xcap::Rect selection = SelectionFor(place, fixture.monitor.physicalWork);
    fixture.bar.Show(fixture.monitor, selection, L"520 × 300");
    ASSERT_TRUE(fixture.bar.IsVisible());
    EXPECT_TRUE(fixture.bar.place() == place);

    fixture.bar.SetHoverIndexForTest(1);  // 保存：气泡「保存 Ctrl+S」
    const xcap::Rect bubble = fixture.bar.BubbleRectForTest(1);
    ASSERT_TRUE(!bubble.Empty());

    const xcap::Rect card = fixture.bar.physicalRect();
    const int gap = fixture.Px(xcap::tok::kDecisionBubbleGap);
    const int expectedHeight = fixture.Px(xcap::tok::kDecisionBubbleH);
    std::printf("    place=%d 气泡 %d,%d %dx%d 卡片 %d,%d\n", static_cast<int>(place), bubble.x,
                bubble.y, bubble.w, bubble.h, card.x, card.y);

    EXPECT_TRUE(std::abs(bubble.h - expectedHeight) <= 1);
    if (place == xcap::LayoutOutput::DBPlace::Above) {
      // 翻到卡片下方 10
      EXPECT_TRUE(std::abs(bubble.y - (card.Bottom() + gap)) <= 1);
    } else {
      // 卡片上方 10
      EXPECT_TRUE(std::abs(bubble.Bottom() - (card.y - gap)) <= 1);
    }
    // 气泡水平盖住按钮中心
    const xcap::DecisionButtonRect& save = fixture.bar.layout().buttons[1];
    const int buttonCenter = card.x + fixture.Px(save.x + save.w / 2.f);
    EXPECT_TRUE(buttonCenter >= bubble.x && buttonCenter < bubble.Right());

    // 气泡内部是高亮白底
    const uint32_t inside =
        fixture.AtPhysical(bubble.x + bubble.w / 2, bubble.y + bubble.h / 2);
    std::printf("    气泡内 A=%d 亮度=%d\n", Alpha(inside), Brightness(inside));
    EXPECT_TRUE(Alpha(inside) >= 240);
    EXPECT_TRUE(Red(inside) > 200 && Blue(inside) > 200);

    // 气泡朝向的一侧之外是透明区：证明气泡只在按钮的提示侧
    const uint32_t outside =
        place == xcap::LayoutOutput::DBPlace::Above
            ? fixture.AtPhysical(bubble.x + bubble.w / 2, bubble.Bottom() + 3)
            : fixture.AtPhysical(bubble.x + bubble.w / 2, bubble.y - 3);
    std::printf("    气泡外侧 A=%d\n", Alpha(outside));
    EXPECT_EQ(0, Alpha(outside));

    fixture.bar.Hide();
  }
}

TEST(decision_bar_bubble_rejects_invalid_index) {
  Fixture fixture;
  ASSERT_TRUE(fixture.Init());
  const xcap::Rect selection = SelectionFor(xcap::LayoutOutput::DBPlace::Below, fixture.monitor.physicalWork);
  fixture.bar.Show(fixture.monitor, selection, L"520 × 300");

  EXPECT_TRUE(fixture.bar.BubbleRectForTest(-1).Empty());
  EXPECT_TRUE(fixture.bar.BubbleRectForTest(xcap::kDecisionButtonCount).Empty());

  // 未悬停时只在几何上留了气泡位，像素必须是透明的（气泡要靠悬停才点亮）
  const xcap::Rect bubble = fixture.bar.BubbleRectForTest(1);
  ASSERT_TRUE(!bubble.Empty());
  EXPECT_EQ(0, Alpha(fixture.AtPhysical(bubble.x + bubble.w / 2, bubble.y + bubble.h / 2)));

  fixture.bar.Hide();
}
