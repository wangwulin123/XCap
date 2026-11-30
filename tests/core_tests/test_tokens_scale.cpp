#include "TestRunner.h"
#include "DesignTokens.h"

using namespace xcap::tok;

TEST(scale_factor_from_dpi) {
  EXPECT_NEAR(1.0f, ScaleFactor(kDpi100), 0.0001f);
  EXPECT_NEAR(1.25f, ScaleFactor(kDpi125), 0.0001f);
  EXPECT_NEAR(1.5f, ScaleFactor(kDpi150), 0.0001f);
  EXPECT_NEAR(2.0f, ScaleFactor(kDpi200), 0.0001f);
}

TEST(scale_dip_to_physical) {
  // 决策条高 44：100% → 44px，150% → 66px，200% → 88px
  EXPECT_NEAR(44.0f, Scale(kDecisionH, kDpi100), 0.0001f);
  EXPECT_NEAR(66.0f, Scale(kDecisionH, kDpi150), 0.0001f);
  EXPECT_NEAR(88.0f, Scale(kDecisionH, kDpi200), 0.0001f);
  // 预览条宽 68：125% → 85px
  EXPECT_NEAR(85.0f, Scale(kPreviewW, kDpi125), 0.0001f);
}

TEST(dip_from_physical) {
  EXPECT_NEAR(44.0f, Dip(66.0f, kDpi150), 0.0001f);
  EXPECT_NEAR(68.0f, Dip(85.0f, kDpi125), 0.0001f);
}

TEST(round_to_pixel_half_up) {
  // 1px 在 150% 下是 1.5px → 进到 2px（否则描边会消失）
  EXPECT_EQ(2, RoundToPx(1.f, kDpi150));
  // 3px 在 150% 下是 4.5px → 5px
  EXPECT_EQ(5, RoundToPx(3.f, kDpi150));
  // 44px 在 150% 下是 66px，正好整除
  EXPECT_EQ(66, RoundToPx(kDecisionH, kDpi150));
  // 100% 下不改变
  EXPECT_EQ(1, RoundToPx(1.f, kDpi100));
}

TEST(round_to_pixel_negative_far_from_zero) {
  // 负坐标（主屏左/上方的副屏）按"远离零"取整，保证不越过边界
  EXPECT_EQ(-2, RoundToPx(-1.f, kDpi150));
  EXPECT_EQ(-44, RoundToPx(-44.f, kDpi100));
}

TEST(duration_tokens_match_prototype) {
  EXPECT_EQ(120, kDurationFastMs);
  EXPECT_EQ(180, kDurationBaseMs);
  EXPECT_EQ(240, kDurationSlowMs);
}

TEST(ease_curves_match_prototype) {
  // --ease: cubic-bezier(.2,0,0,1)；--ease-spring: cubic-bezier(.34,1.4,.64,1)
  EXPECT_NEAR(0.2f, kEase.x1, 0.0001f);
  EXPECT_NEAR(0.0f, kEase.y1, 0.0001f);
  EXPECT_NEAR(0.0f, kEase.x2, 0.0001f);
  EXPECT_NEAR(1.0f, kEase.y2, 0.0001f);

  EXPECT_NEAR(0.34f, kEaseSpring.x1, 0.0001f);
  EXPECT_NEAR(1.4f, kEaseSpring.y1, 0.0001f);
  EXPECT_NEAR(0.64f, kEaseSpring.x2, 0.0001f);
  EXPECT_NEAR(1.0f, kEaseSpring.y2, 0.0001f);
}
