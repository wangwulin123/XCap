// 设置窗几何（原型 P07）：先用纯布局锁死"宽 620、标题 44、三组、页脚 56"这套数值，
// 之后每个小任务（录制器 / 开关与分段 / 前缀与示例 / 即时落盘）只往这套格子里填东西。
#include "TestRunner.h"

#include "ui/SettingsWindow.h"

#include <cmath>

namespace {

bool Near(float expected, float actual) { return std::fabs(expected - actual) < 0.01f; }

}  // namespace

TEST(settings_layout_overall_size) {
  const xcap::SettingsLayout layout = xcap::SolveSettingsLayout();
  // 宽固定 620（原型 .settings），高度按内容累加
  EXPECT_TRUE(Near(620.f, layout.width));
  EXPECT_TRUE(Near(585.f, layout.height));
  // 标题栏 44、页脚 56，正文夹在中间
  EXPECT_TRUE(Near(44.f, layout.titleBar.h));
  EXPECT_TRUE(Near(56.f, layout.footer.h));
  EXPECT_TRUE(Near(44.f, layout.body.y));
  EXPECT_TRUE(Near(layout.height - 56.f, layout.footer.y));
  EXPECT_TRUE(Near(layout.body.h, layout.footer.y - layout.body.y));
}

TEST(settings_layout_body_padding_and_close_button) {
  const xcap::SettingsLayout layout = xcap::SolveSettingsLayout();
  // .set-body padding:0 22px 8px —— 正文左右各留 22
  EXPECT_TRUE(Near(22.f, layout.body.x));
  EXPECT_TRUE(Near(576.f, layout.body.w));
  // 关闭按钮 30×30，右边距 10、在 44 高的标题栏里居中
  EXPECT_TRUE(Near(580.f, layout.closeButton.x));
  EXPECT_TRUE(Near(7.f, layout.closeButton.y));
  EXPECT_TRUE(Near(30.f, layout.closeButton.w));
  EXPECT_TRUE(Near(30.f, layout.closeButton.h));
}

TEST(settings_layout_three_sections_in_order) {
  const xcap::SettingsLayout layout = xcap::SolveSettingsLayout();
  // 三组的行数：快捷键 2、常规 2、文件名 2
  EXPECT_EQ(2, layout.sections[0].rowCount);
  EXPECT_EQ(2, layout.sections[1].rowCount);
  EXPECT_EQ(2, layout.sections[2].rowCount);
  // 只有第一组带说明文案，说明占两行 36
  EXPECT_TRUE(layout.sections[0].desc.h > 0.f);
  EXPECT_TRUE(Near(36.f, layout.sections[0].desc.h));
  EXPECT_TRUE(layout.sections[1].desc.w == 0.f);
  EXPECT_TRUE(layout.sections[2].desc.w == 0.f);
  // 分组自上而下不重叠，且每组标题都在正文区内
  for (size_t i = 0; i < layout.sections.size(); ++i) {
    EXPECT_TRUE(layout.sections[i].title.x == layout.body.x);
    EXPECT_TRUE(Near(18.f, layout.sections[i].title.h));
    if (i > 0) {
      EXPECT_TRUE(layout.sections[i].title.y > layout.sections[i - 1].rows[
                                                   static_cast<size_t>(layout.sections[i - 1].rowCount) - 1]
                                                   .row.y);
    }
  }
  // 前两组有下边线，最后一组没有
  EXPECT_TRUE(Near(219.f, layout.sections[0].lineY));
  EXPECT_TRUE(Near(348.f, layout.sections[1].lineY));
  EXPECT_TRUE(layout.sections[2].lineY < 0.f);
}

TEST(settings_layout_rows_keep_prototype_heights) {
  const xcap::SettingsLayout layout = xcap::SolveSettingsLayout();
  // 行高＝max(44, 控件高 + 上下各 7)
  EXPECT_TRUE(Near(48.f, layout.sections[0].rows[0].row.h));  // 键帽框 34
  EXPECT_TRUE(Near(46.f, layout.sections[0].rows[1].row.h));  // 唤起状态分段 32
  EXPECT_TRUE(Near(44.f, layout.sections[1].rows[0].row.h));  // 开关 22
  EXPECT_TRUE(Near(46.f, layout.sections[1].rows[1].row.h));  // 分段控件 32
  EXPECT_TRUE(Near(46.f, layout.sections[2].rows[0].row.h));  // 前缀输入 32
  EXPECT_TRUE(Near(46.f, layout.sections[2].rows[1].row.h));  // 后缀分段 32
  // 行与行首尾相接（无额外间距），左右撑满正文宽
  EXPECT_TRUE(Near(layout.sections[1].rows[0].row.y + layout.sections[1].rows[0].row.h,
                   layout.sections[1].rows[1].row.y));
  for (const xcap::SettingsSectionLayout& section : layout.sections) {
    for (int i = 0; i < section.rowCount; ++i) {
      EXPECT_TRUE(Near(layout.body.x, section.rows[static_cast<size_t>(i)].row.x));
      EXPECT_TRUE(Near(layout.body.w, section.rows[static_cast<size_t>(i)].row.w));
    }
  }
}

TEST(settings_layout_controls_hug_right_edge) {
  const xcap::SettingsLayout layout = xcap::SolveSettingsLayout();
  const float rightEdge = layout.body.x + layout.body.w;  // 598
  struct Expect {
    int section;
    int row;
    float w;
    float h;
  };
  const Expect expects[] = {
      {0, 0, 172.f, 34.f},  // 快捷键录制框
      {0, 1, 128.f, 32.f},  // 快捷键唤起状态
      {1, 0, 40.f, 22.f},   // 开机自启开关
      {1, 1, 128.f, 32.f},  // 保存格式
      {2, 0, 150.f, 32.f},  // 名字前缀
      {2, 1, 140.f, 32.f},  // 后缀方式
  };
  for (const Expect& item : expects) {
    const xcap::SettingsRowLayout& row =
        layout.sections[static_cast<size_t>(item.section)].rows[static_cast<size_t>(item.row)];
    EXPECT_TRUE(row.hasControl);
    EXPECT_TRUE(Near(item.w, row.control.w));
    EXPECT_TRUE(Near(item.h, row.control.h));
    EXPECT_TRUE(Near(rightEdge, row.control.x + row.control.w));
    // 控件在行内垂直居中
    const float expectedY = row.row.y + (row.row.h - item.h) / 2.f;
    EXPECT_TRUE(Near(expectedY, row.control.y));
    // 左侧文案区与控件之间留 16（.row gap）
    EXPECT_TRUE(Near(item.w + 16.f, row.row.w - row.label.w));
  }
}

TEST(settings_layout_example_card_and_footer) {
  const xcap::SettingsLayout layout = xcap::SolveSettingsLayout();
  // 命名示例卡：紧跟在文件名组两行之后，间距 8、高 40、左右撑满
  const xcap::SettingsSectionLayout& last = layout.sections[2];
  const xcap::SettingsRowLayout& tailRow = last.rows[1];
  EXPECT_TRUE(Near(tailRow.row.y + tailRow.row.h + 8.f, last.exampleCard.y));
  EXPECT_TRUE(Near(40.f, last.exampleCard.h));
  EXPECT_TRUE(Near(layout.body.x, last.exampleCard.x));
  EXPECT_TRUE(Near(layout.body.w, last.exampleCard.w));
  // 页脚：说明文字靠左 18，按钮靠右 18、高 32
  EXPECT_TRUE(Near(18.f, layout.note.x));
  EXPECT_TRUE(Near(32.f, layout.resetButton.h));
  EXPECT_TRUE(Near(620.f - 18.f, layout.resetButton.x + layout.resetButton.w));
}

// 校验提示行（原型 .err-tip/.ok-tip）出现时，快捷键组多占一行、窗口整体变高 26
TEST(settings_layout_reserves_hotkey_tip_line) {
  const xcap::SettingsLayout plain = xcap::SolveSettingsLayout();
  const xcap::SettingsLayout withTip = xcap::SolveSettingsLayout(xcap::SettingsMetrics{}, true);
  EXPECT_TRUE(plain.sections[0].tip.w == 0.f);
  EXPECT_TRUE(Near(18.f, withTip.sections[0].tip.h));
  EXPECT_TRUE(Near(plain.height + 26.f, withTip.height));
  // 提示行紧跟在快捷键组最后一行之下，且仍在第一组下边线之上
  const xcap::SettingsRowLayout& hotkeyRow = withTip.sections[0].rows[1];
  EXPECT_TRUE(Near(hotkeyRow.row.y + hotkeyRow.row.h + 8.f, withTip.sections[0].tip.y));
  EXPECT_TRUE(withTip.sections[0].tip.y + withTip.sections[0].tip.h <=
              withTip.sections[0].lineY);
  EXPECT_TRUE(Near(withTip.sections[0].tip.w, withTip.body.w));
}

// 前缀非法时第三组多一行错误提示（原型 #fnameErr），插在前缀行与后缀行之间
TEST(settings_layout_reserves_prefix_tip_line) {
  const xcap::SettingsLayout plain = xcap::SolveSettingsLayout();
  const xcap::SettingsLayout withTip =
      xcap::SolveSettingsLayout(xcap::SettingsMetrics{}, false, true);
  EXPECT_TRUE(plain.sections[2].tip.w == 0.f);
  EXPECT_TRUE(Near(18.f, withTip.sections[2].tip.h));
  EXPECT_TRUE(Near(plain.height + 26.f, withTip.height));
  const xcap::SettingsRowLayout& prefixRow = withTip.sections[2].rows[0];
  EXPECT_TRUE(Near(prefixRow.row.y + prefixRow.row.h + 8.f, withTip.sections[2].tip.y));
  EXPECT_TRUE(Near(withTip.sections[2].tip.y + withTip.sections[2].tip.h,
                   withTip.sections[2].rows[1].row.y));
  EXPECT_TRUE(Near(26.f, withTip.sections[2].exampleCard.y - plain.sections[2].exampleCard.y));
  // 第一组的提示行互不影响
  EXPECT_TRUE(withTip.sections[0].tip.w == 0.f);
}

// metrics 由调用方实测传入：分段/录制框变宽后，控件右缘仍然贴齐右侧
TEST(settings_layout_follows_measured_control_widths) {
  xcap::SettingsMetrics metrics;
  metrics.hotkeyFieldW = 210.f;
  metrics.hotkeyModeSegW = 140.f;
  metrics.formatSegW = 160.f;
  metrics.suffixSegW = 176.f;
  metrics.prefixEditW = 180.f;
  const xcap::SettingsLayout layout = xcap::SolveSettingsLayout(metrics);
  const float rightEdge = layout.body.x + layout.body.w;
  EXPECT_TRUE(Near(210.f, layout.sections[0].rows[0].control.w));
  EXPECT_TRUE(Near(rightEdge, layout.sections[0].rows[0].control.x + 210.f));
  EXPECT_TRUE(Near(rightEdge, layout.sections[0].rows[1].control.x + 140.f));
  EXPECT_TRUE(Near(rightEdge, layout.sections[1].rows[1].control.x + 160.f));
  EXPECT_TRUE(Near(rightEdge, layout.sections[2].rows[0].control.x + 180.f));
  // 行高随控件高度变化：录制框高 34 固定，所以标题处不变
  EXPECT_TRUE(Near(layout.body.h, 485.f));
}
