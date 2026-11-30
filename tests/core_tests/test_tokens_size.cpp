#include "TestRunner.h"
#include "DesignTokens.h"

using namespace xcap::tok;

TEST(size_decision_bar_matches_prototype) {
  EXPECT_NEAR(44.f, kDecisionH, 0.001f);          // 高 44
  EXPECT_NEAR(8.f, kDecisionGap, 0.001f);        // 距选区 8
  EXPECT_NEAR(10.f, kDecisionInset, 0.001f);     // 落入选区内时内缩 10
  EXPECT_NEAR(5.f, kDecisionPadX, 0.001f);       // 内边距 5
  EXPECT_NEAR(12.f, kDecisionRadius, 0.001f);    // 圆角 12
  EXPECT_NEAR(34.f, kDecisionBtn, 0.001f);       // 图标键 34×34
  EXPECT_NEAR(38.f, kDecisionPrimaryW, 0.001f);  // 主键宽 38
  EXPECT_NEAR(18.f, kDecisionIcon, 0.001f);      // 图标 18
  EXPECT_NEAR(20.f, kDecisionDividerH, 0.001f);  // 分隔线 1×20
  EXPECT_NEAR(26.f, kDecisionBubbleH, 0.001f);   // 气泡高 26
  EXPECT_NEAR(10.f, kDecisionBubbleGap, 0.001f); // 气泡距条 10
}

TEST(size_float_bar_matches_prototype) {
  EXPECT_NEAR(40.f, kFloatBarH, 0.001f);       // 高 40
  EXPECT_NEAR(16.f, kFloatBarTop, 0.001f);     // top 16
  EXPECT_NEAR(12.f, kFloatBarRadius, 0.001f);  // 圆角 12
  EXPECT_NEAR(5.f, kFloatBarPadX, 0.001f);     // 内边距 5
  EXPECT_NEAR(30.f, kFloatBtnH, 0.001f);       // 按钮高 30
  EXPECT_NEAR(12.f, kFloatBtnPadX, 0.001f);    // 按钮内边距 12
  EXPECT_NEAR(17.f, kFloatIcon, 0.001f);       // 图标 17
}

TEST(size_selection_visuals_match_prototype) {
  EXPECT_NEAR(4.f, kSafe, 0.001f);              // 误触阈值 4px
  EXPECT_NEAR(1.f, kOutlineWidth, 0.001f);      // 描边 1px
  EXPECT_NEAR(4.f, kOutlineGlow, 0.001f);       // 光晕 4px
  EXPECT_NEAR(24.f, kOutlineHalo, 0.001f);      // 蓝辉 24px
  EXPECT_NEAR(9.f, kCornerBracket, 0.001f);     // 角标 9×9
  EXPECT_NEAR(2.f, kCornerBracketWidth, 0.001f);  // 角标线宽 2
  EXPECT_NEAR(6.f, kSizeTagGap, 0.001f);        // 标签距选区上边 6
  EXPECT_NEAR(24.f, kSizeTagH, 0.001f);         // 标签高 24
  EXPECT_NEAR(76.f, kSizeTagInsideShift, 0.001f);  // 整屏时左移 76
}

TEST(size_preview_bar_matches_prototype) {
  EXPECT_NEAR(68.f, kPreviewW, 0.001f);            // 宽 68
  EXPECT_NEAR(8.f, kPreviewGap, 0.001f);           // 距采集区 8
  EXPECT_NEAR(8.f, kPreviewSafe, 0.001f);          // 内嵌时内缩 8
  EXPECT_NEAR(10.f, kPreviewRadius, 0.001f);       // 圆角 10
  EXPECT_NEAR(7.f, kPreviewPad, 0.001f);           // 内边距 7
  EXPECT_NEAR(90.f, kPreviewBase, 0.001f);         // 缩略图初始高 90
  EXPECT_NEAR(16.f, kPreviewPerFrame, 0.001f);     // 每帧 +16
  EXPECT_NEAR(3.f, kPreviewProgressH, 0.001f);     // 底部进度 3
  EXPECT_NEAR(32.f, kPreviewMiniBadge, 0.001f);    // 迷你徽标 32×32
  EXPECT_NEAR(8.f, kPreviewFrameGap, 0.001f);      // 帧间隔 8
}

TEST(size_guide_card_and_pill_match_prototype) {
  EXPECT_NEAR(12.f, kGuideRadius, 0.001f);   // 引导卡圆角 12
  EXPECT_NEAR(24.f, kGuidePadX, 0.001f);     // 左右内边距 24
  EXPECT_NEAR(28.f, kPillH, 0.001f);         // 状态胶囊高 28
  EXPECT_NEAR(14.f, kPillTopOffset, 0.001f); // 胶囊距采集区顶 14
}

TEST(size_tray_menu_matches_prototype) {
  EXPECT_NEAR(226.f, kMenuW, 0.001f);        // 宽 226
  EXPECT_NEAR(36.f, kMenuItemH, 0.001f);     // 项高 36
  EXPECT_NEAR(7.f, kMenuPad, 0.001f);        // 内边距 7
  EXPECT_NEAR(12.f, kMenuRadius, 0.001f);    // 圆角 12
  EXPECT_NEAR(17.f, kMenuIcon, 0.001f);      // 图标 17
  EXPECT_NEAR(16.f, kMenuCheck, 0.001f);     // 勾选 16×16
  EXPECT_NEAR(5.f, kMenuSepMargin, 0.001f);  // 分隔线上下各 5
}

TEST(size_settings_window_matches_prototype) {
  EXPECT_NEAR(620.f, kSettingsW, 0.001f);          // 宽 620（原型实渲染值，非规格表 600）
  EXPECT_NEAR(44.f, kSettingsTitleH, 0.001f);      // 标题栏 44
  EXPECT_NEAR(22.f, kSettingsBodyPadX, 0.001f);    // 正文左右 22
  EXPECT_NEAR(56.f, kSettingsFootH, 0.001f);       // 页脚 56
  EXPECT_NEAR(16.f, kSettingsRadius, 0.001f);      // 圆角 16
  EXPECT_NEAR(0.86f, kSettingsMaxHeightRatio, 0.001f);
}

TEST(size_toast_matches_prototype) {
  EXPECT_NEAR(268.f, kToastMinW, 0.001f);      // 最小宽 268
  EXPECT_NEAR(14.f, kToastPadX, 0.001f);       // 内边距 14
  EXPECT_NEAR(12.f, kToastPadY, 0.001f);       // 内边距 12
  EXPECT_NEAR(16.f, kToastRight, 0.001f);      // 右下 16
  EXPECT_NEAR(52.f, kToastBottom, 0.001f);     // 右下 52
  EXPECT_NEAR(12.f, kToastRadius, 0.001f);     // 圆角 12
  EXPECT_NEAR(26.f, kToastIcon, 0.001f);       // 图标 26
  EXPECT_NEAR(2.f, kToastProgressH, 0.001f);   // 进度条 2
  EXPECT_EQ(3000, kToastDurationMs);           // 统一 3s
}

TEST(size_controls_match_prototype) {
  EXPECT_NEAR(34.f, kKeycapH, 0.001f);      // 键帽高 34
  EXPECT_NEAR(10.f, kKeycapPadX, 0.001f);   // 键帽内边距 10
  EXPECT_NEAR(32.f, kSegH, 0.001f);         // 分段控件 32
  EXPECT_NEAR(26.f, kSegItemH, 0.001f);     // 内项 26
  EXPECT_NEAR(40.f, kToggleW, 0.001f);      // 开关 40
  EXPECT_NEAR(22.f, kToggleH, 0.001f);      // 开关 22
  EXPECT_NEAR(18.f, kToggleKnob, 0.001f);   // 球 18
  EXPECT_NEAR(32.f, kButtonH, 0.001f);      // 主要按钮高 32
}

TEST(size_radius_scale_matches_prototype) {
  EXPECT_NEAR(6.f, kRadiusXs, 0.001f);
  EXPECT_NEAR(8.f, kRadiusSm, 0.001f);
  EXPECT_NEAR(10.f, kRadiusMd, 0.001f);
  EXPECT_NEAR(12.f, kRadiusLg, 0.001f);
  EXPECT_NEAR(16.f, kRadiusXl, 0.001f);
  EXPECT_NEAR(999.f, kRadiusFull, 0.001f);
}

TEST(size_font_scale_matches_prototype) {
  EXPECT_NEAR(10.f, kFontHint, 0.001f);        // 热键提示 10.5 → 见下
  EXPECT_NEAR(10.5f, kFontHotkeyHint, 0.001f);
  EXPECT_NEAR(11.5f, kFontSizeTag, 0.001f);    // 尺寸标签 11.5
  EXPECT_NEAR(12.f, kFontDecisionMeta, 0.001f);  // 决策条尺寸 12
  EXPECT_NEAR(12.5f, kFontBtn, 0.001f);        // 浮层按钮 12.5
  EXPECT_NEAR(13.f, kFontMenu, 0.001f);        // 托盘菜单 13
  EXPECT_NEAR(12.5f, kFontToastTitle, 0.001f);
  EXPECT_NEAR(10.5f, kFontToastSub, 0.001f);
  EXPECT_NEAR(13.5f, kFontTitle, 0.001f);
}
