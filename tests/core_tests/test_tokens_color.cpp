#include "TestRunner.h"
#include "DesignTokens.h"

using xcap::tok::Color;
using namespace xcap::tok;

TEST(color_from_rgb_channel_order) {
  const Color c = Color::FromRgb(0x2F6BF6);
  EXPECT_EQ(0x2F, (int)c.r);
  EXPECT_EQ(0x6B, (int)c.g);
  EXPECT_EQ(0xF6, (int)c.b);
  EXPECT_EQ(255, (int)c.a);
}

TEST(color_from_argb_keeps_alpha) {
  const Color c = Color::FromArgb(0x8C0C111C);  // 12,17,28 @ 55%
  EXPECT_EQ(0x0C, (int)c.r);
  EXPECT_EQ(0x11, (int)c.g);
  EXPECT_EQ(0x1C, (int)c.b);
  EXPECT_EQ(0x8C, (int)c.a);
}

TEST(color_to_bgra_for_clipboard_and_d2d) {
  // D2D 使用 BGRA 字节序；这里是「AARRGGBB 整数里把 R/B 互换」的表示
  const Color accent = Color::FromRgb(0x2F6BF6);
  EXPECT_EQ(0xFFF66B2Fu, accent.ToBgra());
  EXPECT_EQ(0xFF2F6BF6u, accent.ToArgb());
}

TEST(color_brand_tokens_match_prototype) {
  EXPECT_EQ(Color::FromRgb(0x2F6BF6), kAccent);
  EXPECT_EQ(Color::FromRgb(0x4C82FF), kAccentHi);
  EXPECT_EQ(Color::FromRgb(0x1B4FD8), kAccentDeep);
  EXPECT_EQ(Color::FromRgb(0xEDF2FF), kAccentSoft);
  EXPECT_EQ(Color::FromRgb(0xC9D8FF), kAccentLine);
}

TEST(color_neutral_tokens_match_prototype) {
  EXPECT_EQ(Color::FromRgb(0x070B14), kInk950);
  EXPECT_EQ(Color::FromRgb(0x0E1421), kInk900);
  EXPECT_EQ(Color::FromRgb(0x161E2E), kInk800);
  EXPECT_EQ(Color::FromRgb(0x243049), kInk700);
  EXPECT_EQ(Color::FromRgb(0xF6F7F9), kPaper);
  EXPECT_EQ(Color::FromRgb(0xEEF0F4), kPaper2);
  EXPECT_EQ(Color::FromRgb(0xFFFFFF), kCard);
  EXPECT_EQ(Color::FromRgb(0xE6E8EE), kLine);
  EXPECT_EQ(Color::FromRgb(0xDBDFE8), kLine2);
  EXPECT_EQ(Color::FromRgb(0xCDD3DF), kLine3);
  EXPECT_EQ(Color::FromRgb(0x101420), kTxt);
  EXPECT_EQ(Color::FromRgb(0x5A6478), kTxt2);
  EXPECT_EQ(Color::FromRgb(0x8A93A6), kTxt3);
  EXPECT_EQ(Color::FromRgb(0xAEB6C6), kTxt4);
}

TEST(color_semantic_tokens_match_prototype) {
  EXPECT_EQ(Color::FromRgb(0x12B76A), kOk);
  EXPECT_EQ(Color::FromRgb(0xE9F8F1), kOkSoft);
  EXPECT_EQ(Color::FromRgb(0xF59E0B), kWarn);
  EXPECT_EQ(Color::FromRgb(0xFFF6E6), kWarnSoft);
  EXPECT_EQ(Color::FromRgb(0xEF4444), kDanger);
  EXPECT_EQ(Color::FromRgb(0xFEECEC), kDangerSoft);
}

TEST(color_overlay_surfaces_match_prototype) {
  // 遮罩：rgba(4,8,16,.54)，拖拽态 .62
  EXPECT_EQ(Color::FromRgb(0x040810), kDimBase);
  EXPECT_NEAR(0.54, kDimAlpha, 0.0001);
  EXPECT_NEAR(0.62, kDimAlphaDrag, 0.0001);

  // 顶部悬浮条 rgba(12,17,28,.92) / 决策条 rgba(12,17,28,.94)
  EXPECT_EQ(Color::FromRgb(0x0C111C), kFloatBarBg);
  EXPECT_NEAR(0.92, kFloatBarAlpha, 0.0001);
  EXPECT_EQ(Color::FromRgb(0x0C111C), kDecisionBarBg);
  EXPECT_NEAR(0.94, kDecisionBarAlpha, 0.0001);

  // 预览条 rgba(10,15,26,.86) / Toast rgba(11,16,27,.95) / 托盘菜单 rgba(255,255,255,.94)
  EXPECT_EQ(Color::FromRgb(0x0A0F1A), kPreviewBg);
  EXPECT_NEAR(0.86, kPreviewAlpha, 0.0001);
  EXPECT_EQ(Color::FromRgb(0x0B101B), kToastBg);
  EXPECT_NEAR(0.95, kToastAlpha, 0.0001);
  EXPECT_EQ(Color::FromRgb(0xFFFFFF), kTrayMenuBg);
  EXPECT_NEAR(0.94, kTrayMenuAlpha, 0.0001);
}

TEST(color_with_alpha_helper) {
  const Color tinted = Color::FromRgb(0x2F6BF6).WithAlpha(0.16f);
  EXPECT_EQ(0x2F, (int)tinted.r);
  EXPECT_EQ(41, (int)tinted.a);  // 0.16 × 255 ≈ 41
}
