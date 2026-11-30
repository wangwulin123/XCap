// P01–P04 视觉核对表（实施计划 T1.11c）：20 项逐条断言，作为阶段验收清单。
//
// 像素级证据分散在同组用例里（test_visual_p01_p02.cpp、test_visual_p03_p04.cpp、
// test_overlay_chrome.cpp、test_overlay_drag.cpp）；本文件只做"令牌 / 纯函数 / 文案"的
// 单点核对，任何一项被改动都会在这里先红。
//
// 已登记并接受的原型差异（无法用现有分层窗 + D2D 填充原语表达）：
//   1. 气泡无软阴影（原型 box-shadow 0 8px 20px rgba(0,0,0,.35)）——需要位图模糊管线。
//   2. 气泡快捷键不是 mono 小键帽（DWrite 单一文本格式，无内联富文本）。
//   3. 卡片/气泡描边是 4 条填充拼出的直角环，12px 圆角处与原型有亚像素差异。
//   4. 选区描边外侧没有光晕/蓝辉（原型 box-shadow 4px 16% + 24px 22%）：人工验收判定为
//      "非预期蓝色阴影"，按需求改成 1px 实线（实施计划 §2.1 C-28）。
#include "LayoutArbiter.h"
#include "TestRunner.h"
#include "ui/DecisionBar.h"
#include "ui/FloatBar.h"

#include <string>

using xcap::tok::kAccent;

TEST(checklist_mask_and_selection_visuals) {
  // 01/02 遮罩压暗：普通 0.54、拖拽 0.62
  EXPECT_NEAR(0.54, xcap::tok::kDimAlpha, 0.001);
  EXPECT_NEAR(0.62, xcap::tok::kDimAlphaDrag, 0.001);
  // 03 描边 1px 品牌蓝
  EXPECT_NEAR(1.f, xcap::tok::kOutlineWidth, 0.001);
  EXPECT_EQ(xcap::tok::Color::FromRgb(0x2F6BF6), kAccent);
  // 04/05 原型的外侧淡环与蓝辉在验收里被判定为"非预期蓝色阴影"，已移除（C-28）
  // 06 角标 9×9、线宽 2
  EXPECT_NEAR(9.f, xcap::tok::kCornerBracket, 0.001);
  EXPECT_NEAR(2.f, xcap::tok::kCornerBracketWidth, 0.001);
}

TEST(checklist_size_tag_visuals) {
  // 07/08 尺寸标签：高 24、圆角 6、底色 rgba(10,15,26,.94)、文字 11.5 #EAF0FF
  EXPECT_NEAR(24.f, xcap::tok::kSizeTagH, 0.001);
  EXPECT_NEAR(6.f, xcap::tok::kRadiusXs, 0.001);
  EXPECT_EQ(xcap::tok::Color::FromRgb(0x0A0F1A), xcap::tok::kPreviewBg);
  EXPECT_NEAR(11.5f, xcap::tok::kFontSizeTag, 0.001);
  EXPECT_EQ(xcap::tok::Color::FromRgb(0xEAF0FF), xcap::tok::kGlassTextDim);

  // 09 距选区上边 6；贴顶内移 8；整屏左移 76（布局仲裁）
  EXPECT_NEAR(6.f, xcap::tok::kSizeTagGap, 0.001);
  xcap::LayoutInput in;
  in.workArea = xcap::RectD{0.0, 0.0, 1920.0, 1040.0};
  in.sizeTag = xcap::SizeD{120.0, 24.0};
  in.sel = xcap::RectD{400.0, 300.0, 600.0, 400.0};
  EXPECT_NEAR(270.0, xcap::Solve(in).sizeTagPos.y, 1e-6);
  in.sel = xcap::RectD{400.0, 20.0, 600.0, 400.0};
  EXPECT_NEAR(28.0, xcap::Solve(in).sizeTagPos.y, 1e-6);
  in.sel = xcap::RectD{2.0, 2.0, 1916.0, 1036.0};
  in.selectionIsFullScreen = true;
  EXPECT_NEAR(78.0, xcap::Solve(in).sizeTagPos.x, 1e-6);
}

TEST(checklist_float_bar_visuals) {
  // 10 悬浮条：距工作区顶 16、高 40、圆角 12
  EXPECT_NEAR(16.f, xcap::tok::kFloatBarTop, 0.001);
  EXPECT_NEAR(40.f, xcap::tok::kFloatBarH, 0.001);
  EXPECT_NEAR(12.f, xcap::tok::kFloatBarRadius, 0.001);
  // 11 文案逐字（原型 .fb-btn）
  EXPECT_EQ(std::wstring(L"截图"), std::wstring(xcap::FloatBarLabel(xcap::FloatBarMode::Capture)));
  EXPECT_EQ(std::wstring(L"长截图"),
            std::wstring(xcap::FloatBarLabel(xcap::FloatBarMode::LongShot)));
  // 12 图标 17、按钮高 30、左右内边距 12、图文间距 7（横排求解）
  EXPECT_NEAR(17.f, xcap::tok::kFloatIcon, 0.001);
  EXPECT_NEAR(30.f, xcap::tok::kFloatBtnH, 0.001);
  EXPECT_NEAR(12.f, xcap::tok::kFloatBtnPadX, 0.001);
  const xcap::FloatBarContent content = xcap::SolveFloatBarContent(80.f, 40.f, 52.f);
  EXPECT_NEAR(17.f, content.buttons[0].iconSize, 0.001);
  EXPECT_NEAR(content.buttons[0].iconX + 17.f + 7.f, content.buttons[0].labelX, 0.01);
}

TEST(checklist_decision_bar_visuals) {
  // 13/14 决策条：高 44、圆角 12
  EXPECT_NEAR(44.f, xcap::tok::kDecisionH, 0.001);
  EXPECT_NEAR(12.f, xcap::tok::kDecisionRadius, 0.001);
  // 15 主键宽 38；16 图标键 34、图标 18
  EXPECT_NEAR(38.f, xcap::tok::kDecisionPrimaryW, 0.001);
  EXPECT_NEAR(34.f, xcap::tok::kDecisionBtn, 0.001);
  EXPECT_NEAR(18.f, xcap::tok::kDecisionIcon, 0.001);
  // 17 元信息 12 号、白 60%
  EXPECT_NEAR(12.f, xcap::tok::kFontDecisionMeta, 0.001);
  EXPECT_NEAR(0.60f, xcap::tok::kDecisionMetaAlpha, 0.001);
  // 18 分隔线 1×20
  EXPECT_NEAR(20.f, xcap::tok::kDecisionDividerH, 0.001);

  const xcap::DecisionBarLayout layout = xcap::SolveDecisionBarLayout(60.f);
  EXPECT_NEAR(1.f, layout.buttons[3].x + layout.buttons[3].w -
                        (layout.width - xcap::tok::kDecisionPadX) + 1.f,
              0.01);
  EXPECT_NEAR(34.f, layout.buttons[0].w, 0.01);
}

TEST(checklist_decision_positions_and_bubbles) {
  // 19 三档：下方 8 → 上方 8 → 选区内右下内缩 10
  xcap::LayoutInput in;
  in.workArea = xcap::RectD{0.0, 0.0, 1920.0, 1040.0};
  in.decisionBar = xcap::SizeD{245.0, 44.0};
  in.sizeTag = xcap::SizeD{120.0, 24.0};
  in.sel = xcap::RectD{400.0, 300.0, 600.0, 400.0};
  xcap::LayoutOutput out = xcap::Solve(in);
  EXPECT_TRUE(out.dbPlace == xcap::LayoutOutput::DBPlace::Below);
  EXPECT_NEAR(708.0, out.decisionPos.y, 1e-6);  // 300 + 400 + 8
  in.sel = xcap::RectD{400.0, 700.0, 600.0, 320.0};
  out = xcap::Solve(in);
  EXPECT_TRUE(out.dbPlace == xcap::LayoutOutput::DBPlace::Above);
  EXPECT_NEAR(648.0, out.decisionPos.y, 1e-6);  // 700 - 8 - 44
  in.sel = xcap::RectD{400.0, 0.0, 600.0, 1040.0};
  in.selectionIsFullScreen = true;
  out = xcap::Solve(in);
  EXPECT_TRUE(out.dbPlace == xcap::LayoutOutput::DBPlace::Inside);

  // 20 气泡文案逐字 + 高 26、距按钮 10
  EXPECT_EQ(std::wstring(L"长截图"), xcap::DecisionActionBubbleText(xcap::DecisionAction::LongShot));
  EXPECT_EQ(std::wstring(L"保存 Ctrl S"),
            xcap::DecisionActionBubbleText(xcap::DecisionAction::Save));
  EXPECT_EQ(std::wstring(L"取消 Esc"), xcap::DecisionActionBubbleText(xcap::DecisionAction::Cancel));
  EXPECT_EQ(std::wstring(L"确认 Enter"),
            xcap::DecisionActionBubbleText(xcap::DecisionAction::Confirm));
  EXPECT_NEAR(26.f, xcap::tok::kDecisionBubbleH, 0.001);
  EXPECT_NEAR(10.f, xcap::tok::kDecisionBubbleGap, 0.001);
}
