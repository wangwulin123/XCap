#include "ui/SettingsWindow.h"

#include <algorithm>

#include "DesignTokens.h"

namespace xcap {
namespace {

// 序号徽标「01」：9.5px 两个数字约 11px，加左右各 5 的内边距
constexpr float kBadgeW = 21.f;
constexpr float kPaneTitleGap = 8.f;  // .pane-t gap:8px

// 每组的行规格：控件高（0 表示该行没有控件）与控件宽
struct RowSpec {
  float controlH;
  float controlW;
};

constexpr RowSpec kSection0Rows[] = {{tok::kHotkeyFieldH, tok::kHotkeyFieldW}};
constexpr RowSpec kSection1Rows[] = {{tok::kToggleH, tok::kToggleW}, {tok::kSegH, 128.f}};
constexpr RowSpec kSection2Rows[] = {{tok::kInputH, tok::kInputW}, {tok::kSegH, 140.f}};

int RowCountOf(int section) {
  switch (section) {
    case 0:
      return 1;
    case 1:
      return 2;
    default:
      return 2;
  }
}

RowSpec SpecOf(int section, int row, const SettingsMetrics& metrics) {
  RowSpec spec = {0.f, 0.f};
  if (section == 0) {
    spec = kSection0Rows[row];
    spec.controlW = metrics.hotkeyFieldW;
  } else if (section == 1) {
    spec = kSection1Rows[row];
    if (row == 1) {
      spec.controlW = metrics.formatSegW;
    }
  } else {
    spec = kSection2Rows[row];
    spec.controlW = row == 0 ? metrics.prefixEditW : metrics.suffixSegW;
  }
  return spec;
}

}  // namespace

SettingsLayout SolveSettingsLayout(const SettingsMetrics& metrics, bool hotkeyTip,
                                   bool prefixTip) {
  SettingsLayout layout;
  layout.width = tok::kSettingsW;

  layout.titleBar = RectF{0.f, 0.f, layout.width, tok::kSettingsTitleH};
  layout.closeButton = RectF{layout.width - tok::kTitlePadRight - tok::kCloseButtonSize,
                             (tok::kSettingsTitleH - tok::kCloseButtonSize) / 2.f,
                             tok::kCloseButtonSize, tok::kCloseButtonSize};
  layout.body = RectF{tok::kSettingsBodyPadX, tok::kSettingsTitleH,
                      layout.width - tok::kSettingsBodyPadX * 2.f, 0.f};
  const float bodyRight = layout.body.x + layout.body.w;

  float y = tok::kSettingsTitleH;
  for (int s = 0; s < 3; ++s) {
    SettingsSectionLayout& section = layout.sections[static_cast<size_t>(s)];
    y += tok::kSectionPadTop;
    section.title = RectF{layout.body.x, y, layout.body.w, tok::kPaneTitleH};
    section.badge = RectF{layout.body.x + metrics.sectionTitleW[static_cast<size_t>(s)] + kPaneTitleGap,
                          y + (tok::kPaneTitleH - tok::kPaneBadgeH) / 2.f, kBadgeW,
                          tok::kPaneBadgeH};

    // 只有第一组有分组说明（原型 P07），文案在 576 宽下固定两行
    float rowsTop = y + tok::kPaneTitleH;
    if (s == 0) {
      section.desc = RectF{layout.body.x, y + tok::kPaneTitleH + tok::kPaneDescGapTop,
                           layout.body.w, tok::kPaneDescLineH * static_cast<float>(tok::kPaneDescLines)};
      rowsTop = section.desc.y + section.desc.h + tok::kPaneDescGapBottom;
    }

    section.rowCount = RowCountOf(s);
    float rowY = rowsTop;
    for (int r = 0; r < section.rowCount; ++r) {
      const RowSpec spec = SpecOf(s, r, metrics);
      const float rowH = std::max(tok::kSettingsRowMinH, spec.controlH + tok::kSettingsRowPadY * 2.f);
      SettingsRowLayout& row = section.rows[static_cast<size_t>(r)];
      row.row = RectF{layout.body.x, rowY, layout.body.w, rowH};
      const float labelW = spec.controlH > 0.f
                               ? layout.body.w - spec.controlW - tok::kSettingsRowGap
                               : layout.body.w;
      row.label = RectF{layout.body.x, rowY + tok::kSettingsRowPadY, labelW,
                        rowH - tok::kSettingsRowPadY * 2.f};
      if (spec.controlH > 0.f) {
        row.hasControl = true;
        row.control = RectF{bodyRight - spec.controlW, rowY + (rowH - spec.controlH) / 2.f,
                            spec.controlW, spec.controlH};
      }
      rowY += rowH;
      // 前缀行的错误提示（原型 #fnameErr 夹在「名字前缀」与「后缀方式」之间）
      if (s == 2 && r == 0 && prefixTip) {
        section.tip = RectF{layout.body.x, rowY + tok::kSettingsTipGapTop, layout.body.w,
                            tok::kSettingsTipH};
        rowY = section.tip.y + section.tip.h;
      }
    }

    // 命名示例卡只属于第三组：紧跟最后一行，间距 8
    if (s == 2) {
      section.exampleCard = RectF{layout.body.x, rowY + tok::kFnameCardGapTop, layout.body.w,
                                  tok::kFnameCardH};
      rowY = section.exampleCard.y + section.exampleCard.h;
    }

    // 快捷键组的校验提示（原型 .err-tip/.ok-tip）：显示时把整组撑高一行
    if (s == 0 && hotkeyTip) {
      section.tip = RectF{layout.body.x, rowY + tok::kSettingsTipGapTop, layout.body.w,
                          tok::kSettingsTipH};
      rowY = section.tip.y + section.tip.h;
    }

    const float padBottom =
        s == 2 ? tok::kSectionPadBottomLast : tok::kSectionPadBottom;
    const float sectionBottom = rowY + padBottom;
    if (s < 2) {
      section.lineY = sectionBottom;  // 边框占 1px，下一组从它下面开始
      y = sectionBottom + 1.f;
    } else {
      section.lineY = -1.f;
      y = sectionBottom;
    }
  }

  layout.body.h = y - layout.body.y + tok::kSettingsBodyPadBottom;
  layout.footer = RectF{0.f, layout.body.y + layout.body.h, layout.width, tok::kSettingsFootH};
  // 页脚：说明靠左 18、按钮靠右 18 并垂直居中（.wb-foot padding 0 18）
  layout.note = RectF{18.f, layout.footer.y, layout.width - 36.f - metrics.resetButtonW,
                      layout.footer.h};
  layout.resetButton =
      RectF{layout.width - 18.f - metrics.resetButtonW,
            layout.footer.y + (tok::kSettingsFootH - tok::kButtonH) / 2.f, metrics.resetButtonW,
            tok::kButtonH};

  // 高度按内容累加（含最后的下边距），窗口据此定尺寸
  layout.height = layout.footer.y + layout.footer.h;
  return layout;
}

}  // namespace xcap
