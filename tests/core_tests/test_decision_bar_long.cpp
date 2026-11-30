// 决策条长截图变体（T2.4d）：「长截图中」标识 + 首键「普通截图」
#include "TestRunner.h"

#include <windows.h>

#include <string>

#include "capture/MonitorManager.h"
#include "ui/D2DRenderer.h"
#include "ui/DecisionBar.h"

using xcap::DecisionAction;
using xcap::DecisionBarLayout;

TEST(decision_bar_long_layout_inserts_label_before_meta) {
  const DecisionBarLayout normal = xcap::SolveDecisionBarLayout(60.f);
  const DecisionBarLayout longMode = xcap::SolveDecisionBarLayout(60.f, 46.f);
  EXPECT_EQ(0.f, normal.labelWidth);
  EXPECT_TRUE(longMode.labelWidth > 0.f);
  EXPECT_TRUE(longMode.width > normal.width);
  // 胶囊在最左：起点＝内边距 + 3，元信息与按钮整体右移
  EXPECT_EQ(xcap::tok::kDecisionPadX + xcap::tok::kPillMarginLeft, longMode.labelX);
  EXPECT_TRUE(longMode.metaX > normal.metaX);
  EXPECT_TRUE(longMode.buttons[0].x > normal.buttons[0].x);
  // 胶囊高度/圆点尺寸取自令牌，长截图下不改变卡片高度
  EXPECT_EQ(normal.height, longMode.height);
}

TEST(decision_bar_long_mode_swaps_first_key_semantics) {
  EXPECT_TRUE(std::wstring(xcap::DecisionActionBubbleText(DecisionAction::LongShot, false)) ==
              L"长截图");
  EXPECT_TRUE(std::wstring(xcap::DecisionActionBubbleText(DecisionAction::LongShot, true)) ==
              L"普通截图");
  EXPECT_TRUE(xcap::DecisionActionIcon(DecisionAction::LongShot, true) == xcap::IconId::ToNormal);
  EXPECT_TRUE(xcap::DecisionActionIcon(DecisionAction::LongShot, false) == xcap::IconId::LongShot);
  // 其余键在长截图下换文案：原型 P05 气泡是「保存长图」「复制长图」
  EXPECT_TRUE(std::wstring(xcap::DecisionActionBubbleText(DecisionAction::Save, true)) ==
              L"保存长图 Ctrl S");
  EXPECT_TRUE(std::wstring(xcap::DecisionActionBubbleText(DecisionAction::Confirm, true)) ==
              L"复制长图 Enter");
  // 普通截图态不受影响
  EXPECT_TRUE(std::wstring(xcap::DecisionActionBubbleText(DecisionAction::Save, false)) ==
              L"保存 Ctrl S");
}

TEST(decision_bar_window_grows_when_long_mode) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  xcap::DecisionBar bar;
  ASSERT_TRUE(bar.Create(::GetModuleHandleW(nullptr), &renderer));
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  const xcap::Rect selection = monitor.physicalWork;

  bar.SetLongMode(false);
  bar.Show(monitor, selection, L"726 × 3200");
  EXPECT_FALSE(bar.longMode());
  const float normalWidth = bar.widthDip();
  EXPECT_EQ(0.f, bar.layout().labelWidth);

  bar.SetLongMode(true);
  bar.Show(monitor, selection, L"726 × 3200");
  EXPECT_TRUE(bar.longMode());
  EXPECT_TRUE(bar.widthDip() > normalWidth);
  EXPECT_TRUE(bar.layout().labelWidth > 0.f);
  bar.Hide();
}
