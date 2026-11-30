// T1.4d 浮层仲裁优先级：决策条 > 状态胶囊 > 预览条。
// 依据：P11 降级与仲裁（docs/XCap-原型-v2-2026-11-29.html L1494-L1498）
//   "位置冲突时低优先级者让位（胶囊改贴对侧，预览条降级）"；
//   胶囊规格：高 28（tok::kPillH）、距采集区顶 14（tok::kPillTopOffset）、水平居中
//   （原型 .lf-tip L1450-L1452 的 translateX(-50%) + setLFState L1990-L1993 的 top = area.y + 14）。
// 本实现的"改贴对侧"：决策条落在选区上方（Above）时胶囊优先贴选区下侧，否则优先贴上侧；
//   仍冲突则依次尝试同侧外侧与对侧外侧，最后回落默认位置。
//   这样胶囊始终待在决策条对面，且不会压住决策条的任何按钮。
#include "LayoutArbiter.h"
#include "TestRunner.h"

#include <cstdio>

using xcap::LayoutInput;
using xcap::LayoutOutput;
using xcap::PointD;
using xcap::RectD;
using xcap::SizeD;

namespace {

constexpr double kEps = 1e-9;

LayoutInput BaseInput() {
  LayoutInput in;
  in.workArea = RectD{0.0, 0.0, 1920.0, 1040.0};
  in.decisionBar = SizeD{220.0, 44.0};
  in.preview = SizeD{68.0, 0.0};
  in.sizeTag = SizeD{120.0, 24.0};
  in.statePill = SizeD{96.0, 28.0};
  in.sel = RectD{400.0, 300.0, 600.0, 400.0};
  in.frameCount = 0;
  in.longMode = true;
  return in;
}

RectD RectAt(PointD p, SizeD s) { return RectD{p.x, p.y, s.w, s.h}; }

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

TEST(layout_pill_sits_top_inside_when_decision_is_below) {
  const LayoutInput in = BaseInput();
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::DBPlace::Below, out.dbPlace);
  // 水平居中：400 + 600 / 2 - 96 / 2 = 652；贴上侧内边距 14 → 300 + 14 = 314
  EXPECT_NEAR(652.0, out.pillPos.x, kEps);
  EXPECT_NEAR(314.0, out.pillPos.y, kEps);
}

TEST(layout_pill_flips_to_opposite_side_when_decision_is_above) {
  LayoutInput in = BaseInput();
  in.sel = RectD{400.0, 600.0, 600.0, 430.0};  // 底 1030：下方放不下，决策条翻到上方
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::DBPlace::Above, out.dbPlace);
  // 胶囊改贴对侧（下内）：1030 - 28 - 14 = 988
  EXPECT_NEAR(652.0, out.pillPos.x, kEps);
  EXPECT_NEAR(988.0, out.pillPos.y, kEps);
}

TEST(layout_pill_clamps_inside_work_area) {
  LayoutInput in = BaseInput();
  in.sel = RectD{1870.0, 300.0, 50.0, 400.0};  // 选区贴屏右，胶囊居中会伸出工作区
  const LayoutOutput out = xcap::Solve(in);

  // 居中位置 1847，但右边缘只能到 1920 → 夹到 1920 - 96 = 1824
  EXPECT_NEAR(1824.0, out.pillPos.x, kEps);
  EXPECT_NEAR(314.0, out.pillPos.y, kEps);
}

TEST(layout_decision_wins_over_preview_regardless_of_frame_count) {
  // 决策条先占位、预览条自己降级：帧数变化只影响预览条，不影响决策条
  LayoutInput in = BaseInput();
  in.sel = RectD{400.0, 300.0, 600.0, 700.0};  // 底 1000：下方 1008 + 44 放不下 → 上方
  in.frameCount = 0;
  const LayoutOutput shortShot = xcap::Solve(in);
  in.frameCount = 20;  // 90 + 320 = 410，高度被采集区高 700 容得下
  const LayoutOutput longShot = xcap::Solve(in);

  EXPECT_TRUE(shortShot.decisionPos.x == longShot.decisionPos.x);
  EXPECT_TRUE(shortShot.decisionPos.y == longShot.decisionPos.y);
  EXPECT_TRUE(shortShot.dbPlace == longShot.dbPlace);
  EXPECT_NEAR(410.0, longShot.previewHeight, kEps);
}

/* -------------------------------------------------------------------------
   以下 golden 用例逐例从原型算法推导（行号见各用例注释），作为矩阵回归的锚点。
   ------------------------------------------------------------------------- */

TEST(layout_golden_decision_below_preview_right) {
  // work 1920×1040、sel {400,300,600,400}、决策条 220×44、预览条宽 68、0 帧、胶囊 96×28
  // 决策条：below = 700 + 8 = 708，708 + 44 = 752 <= 1040 → Below；left = 1000 - 220 = 780（L1908-L1913）
  // 尺寸标签：400、300 - 6 - 24 = 270（L1689）
  // 胶囊：贴顶内 300 + 14 = 314，居中 400 + 300 - 48 = 652（L1990-L1993）
  // 预览条：1000 + 8 + 68 = 1076 <= 1912 → Right，top = 300，高 90 + 0 × 16（L1946-L1949）
  const LayoutInput in = BaseInput();
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::DBPlace::Below, out.dbPlace);
  EXPECT_EQ(LayoutOutput::PVPlace::Right, out.pvPlace);
  EXPECT_NEAR(780.0, out.decisionPos.x, kEps);
  EXPECT_NEAR(708.0, out.decisionPos.y, kEps);
  EXPECT_NEAR(400.0, out.sizeTagPos.x, kEps);
  EXPECT_NEAR(270.0, out.sizeTagPos.y, kEps);
  EXPECT_NEAR(652.0, out.pillPos.x, kEps);
  EXPECT_NEAR(314.0, out.pillPos.y, kEps);
  EXPECT_NEAR(1008.0, out.previewPos.x, kEps);
  EXPECT_NEAR(300.0, out.previewPos.y, kEps);
  EXPECT_NEAR(90.0, out.previewHeight, kEps);
}

TEST(layout_golden_decision_above_preview_right) {
  // sel {400,600,600,430}：below = 1030 + 8 = 1038，+44 = 1082 > 1040 → 翻上方
  // above = 600 - 8 - 44 = 548 >= 4 → Above；left 仍右对齐 780（L1914）
  // 胶囊改贴对侧：1030 - 28 - 14 = 988
  // 预览条：1000 + 76 = 1076 <= 1912 → Right，top = 600
  LayoutInput in = BaseInput();
  in.sel = RectD{400.0, 600.0, 600.0, 430.0};
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::DBPlace::Above, out.dbPlace);
  EXPECT_NEAR(780.0, out.decisionPos.x, kEps);
  EXPECT_NEAR(548.0, out.decisionPos.y, kEps);
  EXPECT_NEAR(988.0, out.pillPos.y, kEps);
  EXPECT_NEAR(1008.0, out.previewPos.x, kEps);
  EXPECT_NEAR(600.0, out.previewPos.y, kEps);
}

TEST(layout_golden_full_screen_long_shot) {
  // 整屏选中 sel {0,0,1920,1040}、4 帧
  // 决策条：下 1048 越界、上 -52 越界 → Inside，top = max(10, 1040 - 44 - 10) = 986；
  //         left = 1920 - 10 - 220 = 1690（L1916-L1918）
  // 尺寸标签：整屏内移 left = 0 + 76 = 76、top = 0 + 10 = 10（L1688）
  // 胶囊：贴上内 14、居中 960 - 48 = 912
  // 预览条：右 1920 + 76 越界、左 -76 越界 → Inside 右上内缩 8：left = 1920 - 68 - 8 = 1844、top = 8；
  //         高 = 90 + 4 × 16 = 154（L1952-L1954、L1936）
  LayoutInput in = BaseInput();
  in.sel = RectD{0.0, 0.0, 1920.0, 1040.0};
  in.selectionIsFullScreen = true;
  in.frameCount = 4;
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::DBPlace::Inside, out.dbPlace);
  EXPECT_NEAR(1690.0, out.decisionPos.x, kEps);
  EXPECT_NEAR(986.0, out.decisionPos.y, kEps);
  EXPECT_NEAR(76.0, out.sizeTagPos.x, kEps);
  EXPECT_NEAR(10.0, out.sizeTagPos.y, kEps);
  EXPECT_NEAR(912.0, out.pillPos.x, kEps);
  EXPECT_NEAR(14.0, out.pillPos.y, kEps);
  EXPECT_EQ(LayoutOutput::PVPlace::Inside, out.pvPlace);
  EXPECT_NEAR(1844.0, out.previewPos.x, kEps);
  EXPECT_NEAR(8.0, out.previewPos.y, kEps);
  EXPECT_NEAR(154.0, out.previewHeight, kEps);
}

TEST(layout_golden_mini_badge_on_short_capture_area) {
  // work 1280×680、sel {2,300,1276,40}、2 帧
  // 决策条：below = 340 + 8 = 348，+44 = 392 <= 680 → Below；left = 1278 - 220 = 1058
  // 胶囊：贴上内 314、居中 640 - 48 = 592
  // 预览条：右 1278 + 76 = 1354 > 1272、左 2 - 76 < 8 → 内嵌要求 sel.h >= 40 + 8 不成立 → 迷你徽标
  //         右上内缩 8：left = 1278 - 32 - 8 = 1238、top = 300 + 8 = 308，高 32（P11 L1475）
  LayoutInput in;
  in.workArea = RectD{0.0, 0.0, 1280.0, 680.0};
  in.decisionBar = SizeD{220.0, 44.0};
  in.preview = SizeD{68.0, 0.0};
  in.sizeTag = SizeD{120.0, 24.0};
  in.statePill = SizeD{96.0, 28.0};
  in.sel = RectD{2.0, 300.0, 1276.0, 40.0};
  in.frameCount = 2;
  in.longMode = true;
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::DBPlace::Below, out.dbPlace);
  // left = 1278 - 220 = 1058，但工作区右 - 4 - 220 = 1056 → 夹到 1056
  EXPECT_NEAR(1056.0, out.decisionPos.x, kEps);
  EXPECT_NEAR(348.0, out.decisionPos.y, kEps);
  EXPECT_NEAR(592.0, out.pillPos.x, kEps);
  EXPECT_NEAR(314.0, out.pillPos.y, kEps);
  EXPECT_EQ(LayoutOutput::PVPlace::Mini, out.pvPlace);
  EXPECT_NEAR(1238.0, out.previewPos.x, kEps);
  EXPECT_NEAR(308.0, out.previewPos.y, kEps);
  EXPECT_NEAR(32.0, out.previewHeight, kEps);
}

TEST(layout_golden_secondary_monitor) {
  // 副屏工作区 {1920,0,1280,720}、sel {1930,100,200,600}
  // 决策条：below = 700 + 8 = 708，+44 = 752 > 720 → above = 100 - 52 = 48 >= 4 → Above；
  //         left = 2130 - 220 = 1910 < 工作区左 + 4 = 1924 → 夹到 1924
  // 尺寸标签：1930、100 - 30 = 70
  // 胶囊改贴对侧（决策条在上方 → 贴下内）：700 - 28 - 14 = 658、居中 2030 - 48 = 1982
  // 预览条：2130 + 76 = 2206 <= 1920 + 1280 - 8 → Right，top = 100
  LayoutInput in;
  in.workArea = RectD{1920.0, 0.0, 1280.0, 720.0};
  in.decisionBar = SizeD{220.0, 44.0};
  in.preview = SizeD{68.0, 0.0};
  in.sizeTag = SizeD{120.0, 24.0};
  in.statePill = SizeD{96.0, 28.0};
  in.sel = RectD{1930.0, 100.0, 200.0, 600.0};
  in.longMode = true;
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::DBPlace::Above, out.dbPlace);
  EXPECT_NEAR(1924.0, out.decisionPos.x, kEps);
  EXPECT_NEAR(48.0, out.decisionPos.y, kEps);
  EXPECT_NEAR(1930.0, out.sizeTagPos.x, kEps);
  EXPECT_NEAR(70.0, out.sizeTagPos.y, kEps);
  EXPECT_NEAR(1982.0, out.pillPos.x, kEps);
  EXPECT_NEAR(658.0, out.pillPos.y, kEps);
  EXPECT_EQ(LayoutOutput::PVPlace::Right, out.pvPlace);
  EXPECT_NEAR(2138.0, out.previewPos.x, kEps);
  EXPECT_NEAR(100.0, out.previewPos.y, kEps);
}

TEST(layout_matrix_floats_never_clip_and_never_overlap) {
  // 5 种工作区（含副屏负原点）× 12 种选区（含整屏、贴四角、极窄极矮）× 2 档帧数
  // × 2 档决策条宽 × 2 档胶囊宽 = 480 组合；逐例断言：
  //   ① 四类浮层全部落在工作区内（工作区已扣任务栏 → 等价于"不裁切、不压任务栏"）
  //   ② 决策条与预览条互不重叠（P11 L1498 仲裁优先级）
  //   ③ 胶囊不与决策条重叠、预览条不与胶囊重叠（低优先级让位）
  const RectD works[] = {
      RectD{0.0, 0.0, 1920.0, 1040.0},  RectD{0.0, 0.0, 1280.0, 680.0},
      RectD{1920.0, 0.0, 1280.0, 720.0}, RectD{0.0, 0.0, 2560.0, 1400.0},
      RectD{-1280.0, 0.0, 1280.0, 700.0}};
  // 选区按工作区比例给出：左、上、宽、高
  const double rects[][4] = {
      {0.0, 0.0, 1.0, 1.0},      {0.1, 0.1, 0.4, 0.4},      {0.55, 0.5, 0.45, 0.5},
      {0.0, 0.0, 0.05, 0.05},    {0.95, 0.9, 0.05, 0.1},    {0.2, 0.0, 0.6, 1.0},
      {0.0, 0.45, 1.0, 0.1},     {0.3, 0.3, 0.4, 0.05},     {0.02, 0.02, 0.96, 0.96},
      {0.5, 0.02, 0.5, 0.2},     {0.0, 0.8, 0.3, 0.2},      {0.25, 0.25, 0.5, 0.5}};
  const int frames[] = {0, 6};
  const double decisionWidths[] = {220.0, 260.0};
  const double pillWidths[] = {96.0, 140.0};

  int cases = 0;
  int violations = 0;
  for (const RectD& work : works) {
    for (const auto& frac : rects) {
      LayoutInput in;
      in.workArea = work;
      in.sel = RectD{work.x + work.w * frac[0], work.y + work.h * frac[1], work.w * frac[2],
                     work.h * frac[3]};
      in.selectionIsFullScreen = in.sel.w > work.w * 0.9 && in.sel.h > work.h * 0.9;
      in.sizeTag = SizeD{120.0, 24.0};
      in.preview = SizeD{68.0, 0.0};
      in.longMode = true;
      for (int frameCount : frames) {
        in.frameCount = frameCount;
        for (double decisionW : decisionWidths) {
          in.decisionBar = SizeD{decisionW, 44.0};
          for (double pillW : pillWidths) {
            in.statePill = SizeD{pillW, 28.0};
            ++cases;
            const LayoutOutput out = xcap::Solve(in);
            const RectD decision = RectAt(out.decisionPos, in.decisionBar);
            // 迷你徽标态下预览条宽高同为 32，其余档位宽度取实测 68
            const double previewW =
                out.pvPlace == LayoutOutput::PVPlace::Mini ? out.previewHeight : in.preview.w;
            const RectD preview = RectAt(out.previewPos, SizeD{previewW, out.previewHeight});
            const RectD pill = RectAt(out.pillPos, in.statePill);
            const RectD tag = RectAt(out.sizeTagPos, in.sizeTag);

            const bool ok = Inside(decision, work) && Inside(preview, work) && Inside(pill, work) &&
                            Inside(tag, work) && !Overlaps(decision, preview) &&
                            !Overlaps(decision, pill) && !Overlaps(pill, preview);
            if (!ok) {
              if (violations == 0) {
                std::printf("首例违例：work=(%g,%g,%g,%g) sel=(%g,%g,%g,%g) frames=%d 条宽=%g 胶囊宽=%g\n",
                            work.x, work.y, work.w, work.h, in.sel.x, in.sel.y, in.sel.w, in.sel.h,
                            frameCount, decisionW, pillW);
                std::printf("  决策条=(%g,%g,%g,%g) 预览条=(%g,%g,%g,%g) 胶囊=(%g,%g,%g,%g) 标签=(%g,%g,%g,%g)\n",
                            decision.x, decision.y, decision.w, decision.h, preview.x, preview.y,
                            preview.w, preview.h, pill.x, pill.y, pill.w, pill.h, tag.x, tag.y, tag.w,
                            tag.h);
              }
              ++violations;
            }
          }
        }
      }
    }
  }

  EXPECT_TRUE(cases >= 200);
  EXPECT_EQ(0, violations);
}
