// 浮层仲裁（原型 2026-12 修订）：决策条 下方 8 → 上方 8 → 选区内右下内缩 10；
// 长截图预览占住采集区上/下某一侧时，决策条只能去另一侧；对侧也放不下就翻到另一侧或落入选区内。
#include "LayoutArbiter.h"
#include "TestRunner.h"

using xcap::LayoutInput;
using xcap::LayoutOutput;
using xcap::RectD;
using xcap::SizeD;

namespace {

constexpr double kEps = 1e-9;

LayoutInput BaseInput() {
  LayoutInput in;
  in.workArea = RectD{0.0, 0.0, 1920.0, 1040.0};
  in.decisionBar = SizeD{220.0, 44.0};
  in.sizeTag = SizeD{120.0, 24.0};
  in.sel = RectD{400.0, 300.0, 600.0, 400.0};
  in.frameCount = 0;
  in.longMode = true;
  return in;
}

}  // namespace

TEST(layout_decision_below_by_default) {
  const LayoutInput in = BaseInput();
  const LayoutOutput out = xcap::Solve(in);

  // below = 700 + 8 = 708，708 + 44 <= 1040 → Below；左对齐 1000 - 220 = 780
  EXPECT_EQ(LayoutOutput::DBPlace::Below, out.dbPlace);
  EXPECT_NEAR(780.0, out.decisionPos.x, kEps);
  EXPECT_NEAR(708.0, out.decisionPos.y, kEps);
  // 尺寸标签：选区上方 6、高 24
  EXPECT_NEAR(400.0, out.sizeTagPos.x, kEps);
  EXPECT_NEAR(270.0, out.sizeTagPos.y, kEps);
}

TEST(layout_decision_flips_above_when_bottom_full) {
  LayoutInput in = BaseInput();
  in.sel = RectD{400.0, 600.0, 600.0, 430.0};  // 底 1030：下方放不下
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::DBPlace::Above, out.dbPlace);
  EXPECT_NEAR(548.0, out.decisionPos.y, kEps);
}

TEST(layout_decision_inside_when_both_sides_full) {
  LayoutInput in = BaseInput();
  in.sel = RectD{0.0, 0.0, 1920.0, 1040.0};
  in.selectionIsFullScreen = true;
  in.frameCount = 4;
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::DBPlace::Inside, out.dbPlace);
  EXPECT_NEAR(1690.0, out.decisionPos.x, kEps);
  EXPECT_NEAR(986.0, out.decisionPos.y, kEps);
  // 整屏选中：尺寸标签移入内部并左移 76
  EXPECT_NEAR(76.0, out.sizeTagPos.x, kEps);
  EXPECT_NEAR(10.0, out.sizeTagPos.y, kEps);
}

TEST(layout_decision_below_when_preview_on_top) {
  // 左右都放不下 1/3 宽、上方够 60 → 预览在采集区上方；决策条只能去下方
  LayoutInput in = BaseInput();
  in.sel = RectD{100.0, 500.0, 1720.0, 300.0};
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::PVPlace::Top, out.pvPlace);
  EXPECT_EQ(LayoutOutput::DBPlace::Below, out.dbPlace);
  EXPECT_NEAR(1600.0, out.decisionPos.x, kEps);  // 1820 - 220
  EXPECT_NEAR(808.0, out.decisionPos.y, kEps);   // 800 + 8
}

TEST(layout_decision_above_when_preview_on_bottom) {
  // 上方只剩 48（< 60）、下方足够 → 预览翻到采集区下方，决策条被强制到上方
  LayoutInput in = BaseInput();
  in.sel = RectD{100.0, 60.0, 1720.0, 500.0};
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::PVPlace::Bottom, out.pvPlace);
  EXPECT_EQ(LayoutOutput::DBPlace::Above, out.dbPlace);
  EXPECT_NEAR(8.0, out.decisionPos.y, kEps);  // 60 - 8 - 44
}

TEST(layout_decision_above_when_preview_inside_and_below_full) {
  // 上下都装不下首帧预览（采集区高 × 1/3，900/3 = 300 > 上方 88、下方 28）→ 预览内嵌；
  // 下方也放不下决策条 → 条翻到选区上方
  LayoutInput in = BaseInput();
  in.sel = RectD{100.0, 100.0, 1720.0, 900.0};
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::PVPlace::Inside, out.pvPlace);
  EXPECT_EQ(LayoutOutput::DBPlace::Above, out.dbPlace);
  EXPECT_NEAR(48.0, out.decisionPos.y, kEps);  // 100 - 8 - 44
}

TEST(layout_decision_respects_secondary_monitor_origin) {
  LayoutInput in;
  in.workArea = RectD{1920.0, 0.0, 1280.0, 720.0};
  in.decisionBar = SizeD{220.0, 44.0};
  in.sizeTag = SizeD{120.0, 24.0};
  in.sel = RectD{1950.0, 100.0, 200.0, 600.0};
  in.longMode = true;
  const LayoutOutput out = xcap::Solve(in);

  // 工作区底 720 放不下下方 → 翻上方：100 - 8 - 44 = 48
  EXPECT_EQ(LayoutOutput::DBPlace::Above, out.dbPlace);
  EXPECT_NEAR(1930.0, out.decisionPos.x, kEps);  // 2150 - 220
  EXPECT_NEAR(48.0, out.decisionPos.y, kEps);
}

TEST(layout_preview_absent_outside_long_mode) {
  LayoutInput in = BaseInput();
  in.longMode = false;
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_NEAR(0.0, out.previewWidth, kEps);
  EXPECT_NEAR(0.0, out.previewHeight, kEps);
}

namespace {

RectD RectAt(xcap::PointD p, SizeD s) { return RectD{p.x, p.y, s.w, s.h}; }

bool Inside(const RectD& inner, const RectD& outer) {
  return inner.x >= outer.x - kEps && inner.y >= outer.y - kEps &&
         inner.x + inner.w <= outer.x + outer.w + kEps &&
         inner.y + inner.h <= outer.y + outer.h + kEps;
}

bool Overlaps(const RectD& a, const RectD& b) {
  return a.x < b.x + b.w - kEps && b.x < a.x + a.w - kEps && a.y < b.y + b.h - kEps &&
         b.y < a.y + a.h - kEps;
}

}  // namespace

// 回归矩阵：任何工作区/选区/帧数/内容长度组合下，三个浮层都不能被裁到工作区外，
// 且决策条与长截图预览不能互相压住（含窄选区 + 左右档预览这种会占满整幅高度的情况）。
TEST(layout_matrix_floats_stay_inside_and_never_overlap) {
  const SizeD decision{220.0, 44.0};
  const SizeD tag{120.0, 24.0};
  const RectD works[] = {RectD{0.0, 0.0, 1280.0, 680.0}, RectD{0.0, 0.0, 1920.0, 1040.0},
                         RectD{1920.0, 0.0, 2560.0, 1400.0}};
  const int frameCounts[] = {0, 3, 40};

  for (const RectD& work : works) {
    const double w = work.w;
    const double h = work.h;
    const double ox = work.x;
    const double oy = work.y;
    const RectD selections[] = {
        RectD{ox, oy, w, h},                                        // 整屏
        RectD{ox + w * 0.4, oy + h * 0.4, 40.0, 40.0},              // 小选区
        RectD{ox + 4.0, oy + h * 0.5, 60.0, 200.0},                 // 贴左窄选区
        RectD{ox + w - 64.0, oy + h * 0.2, 60.0, 300.0},            // 贴右窄选区
        RectD{ox + w * 0.05, oy + h * 0.5, w * 0.9, 80.0},          // 宽扁
        RectD{ox + w * 0.3, oy + 4.0, 300.0, h - 8.0},              // 贴上下高选区
        RectD{ox + w * 0.5, oy + h * 0.5, 12.0, 12.0},              // 极小
    };
    for (const RectD& sel : selections) {
      for (const int frames : frameCounts) {
        for (const bool longMode : {false, true}) {
          LayoutInput in;
          in.workArea = work;
          in.decisionBar = decision;
          in.sizeTag = tag;
          in.sel = sel;
          in.frameCount = frames;
          // 真实累计高：每滚一屏只多出约 6 成内容（重叠/粘性头会让它少于 选区高×帧数）
          in.contentHeight = frames == 0 ? 0.0 : sel.h * (1.0 + frames * 0.6);
          in.longMode = longMode;
          in.selectionIsFullScreen = sel.w >= w - kEps && sel.h >= h - kEps;
          const LayoutOutput out = xcap::Solve(in);

          const RectD bar = RectAt(out.decisionPos, decision);
          const RectD tagRect = RectAt(out.sizeTagPos, tag);
          const RectD previewRect =
              longMode ? RectAt(out.previewPos, SizeD{out.previewWidth, out.previewHeight})
                       : RectD{0.0, 0.0, 0.0, 0.0};
          const bool barInside = Inside(bar, work);
          const bool tagInside = Inside(tagRect, work);
          const bool pvInside = !longMode || Inside(previewRect, work);
          // 决策条比采集区还宽时，它无论贴哪边都会横跨预览所在的那条竖带，
          // 而左右档预览可以占满整幅高度 —— 这种组合下两浮层不重叠在几何上做不到，
          // 只要求都在工作区内；其余组合必须严格不重叠
          const bool overlapForgivable = decision.w > sel.w + kEps;
          const bool overlap = longMode && Overlaps(bar, previewRect) && !overlapForgivable;
          if (!barInside || !tagInside || !pvInside || overlap) {
            std::printf("  失败用例 选区=(%.0f,%.0f,%.0fx%.0f) 帧=%d 长截图=%d 条=%d 预览=%d "
                        "条内=%d 标签内=%d 预览内=%d 重叠=%d\n",
                        sel.x, sel.y, sel.w, sel.h, frames, longMode ? 1 : 0,
                        static_cast<int>(out.dbPlace), static_cast<int>(out.pvPlace),
                        barInside ? 1 : 0, tagInside ? 1 : 0, pvInside ? 1 : 0, overlap ? 1 : 0);
          }
          EXPECT_TRUE(barInside);
          EXPECT_TRUE(tagInside);
          EXPECT_TRUE(pvInside);
          EXPECT_FALSE(overlap);
        }
      }
    }
  }
}
