// 设计令牌：全部取自产品原型 docs/XCap-原型-v2-2026-11-29.html（实施计划 D15）
// 单位：DIP（100% 缩放下的逻辑像素）；颜色：sRGB。
// 禁止在其它文件里散落魔法数字/颜色，一律引用这里。
#pragma once

#include <cstdint>

namespace xcap::tok {

// ---------------------------------------------------------------------------
// 颜色
// ---------------------------------------------------------------------------
struct Color {
  uint8_t a = 255;
  uint8_t r = 0;
  uint8_t g = 0;
  uint8_t b = 0;

  // 0xAARRGGBB
  static constexpr Color FromArgb(uint32_t argb) {
    return Color{static_cast<uint8_t>((argb >> 24) & 0xFF), static_cast<uint8_t>((argb >> 16) & 0xFF),
                 static_cast<uint8_t>((argb >> 8) & 0xFF), static_cast<uint8_t>(argb & 0xFF)};
  }

  // 0xRRGGBB，不透明
  static constexpr Color FromRgb(uint32_t rgb) {
    return Color{255, static_cast<uint8_t>((rgb >> 16) & 0xFF), static_cast<uint8_t>((rgb >> 8) & 0xFF),
                 static_cast<uint8_t>(rgb & 0xFF)};
  }

  constexpr uint32_t ToArgb() const {
    return (static_cast<uint32_t>(a) << 24) | (static_cast<uint32_t>(r) << 16) |
           (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
  }

  // D2D / 剪贴板使用的 BGRA 排列（以 0xAARRGGBB 形式的整数表达 R/B 互换）
  constexpr uint32_t ToBgra() const {
    return (static_cast<uint32_t>(a) << 24) | (static_cast<uint32_t>(b) << 16) |
           (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(r);
  }

  constexpr Color WithAlpha(float alpha) const {
    const float clamped = alpha < 0.f ? 0.f : (alpha > 1.f ? 1.f : alpha);
    return Color{static_cast<uint8_t>(clamped * 255.f + 0.5f), r, g, b};
  }

  constexpr Color WithAlphaByte(uint8_t alpha) const { return Color{alpha, r, g, b}; }

  bool operator==(const Color&) const = default;
};

// 中性色（冷调）
inline constexpr Color kInk950 = Color::FromRgb(0x070B14);
inline constexpr Color kInk900 = Color::FromRgb(0x0E1421);
inline constexpr Color kInk800 = Color::FromRgb(0x161E2E);
inline constexpr Color kInk700 = Color::FromRgb(0x243049);
inline constexpr Color kPaper = Color::FromRgb(0xF6F7F9);
inline constexpr Color kPaper2 = Color::FromRgb(0xEEF0F4);
inline constexpr Color kCard = Color::FromRgb(0xFFFFFF);
inline constexpr Color kLine = Color::FromRgb(0xE6E8EE);
inline constexpr Color kLine2 = Color::FromRgb(0xDBDFE8);
inline constexpr Color kLine3 = Color::FromRgb(0xCDD3DF);
inline constexpr Color kTxt = Color::FromRgb(0x101420);
inline constexpr Color kTxt2 = Color::FromRgb(0x5A6478);
inline constexpr Color kTxt3 = Color::FromRgb(0x8A93A6);
inline constexpr Color kTxt4 = Color::FromRgb(0xAEB6C6);

// 品牌
inline constexpr Color kAccent = Color::FromRgb(0x2F6BF6);
inline constexpr Color kAccentHi = Color::FromRgb(0x4C82FF);
inline constexpr Color kAccentDeep = Color::FromRgb(0x1B4FD8);
inline constexpr Color kAccentSoft = Color::FromRgb(0xEDF2FF);
inline constexpr Color kAccentLine = Color::FromRgb(0xC9D8FF);

// 语义
inline constexpr Color kOk = Color::FromRgb(0x12B76A);
inline constexpr Color kOkSoft = Color::FromRgb(0xE9F8F1);
inline constexpr Color kWarn = Color::FromRgb(0xF59E0B);
inline constexpr Color kWarnSoft = Color::FromRgb(0xFFF6E6);
inline constexpr Color kDanger = Color::FromRgb(0xEF4444);
inline constexpr Color kDangerSoft = Color::FromRgb(0xFEECEC);

// ---------------------------------------------------------------------------
// 遮罩与深色玻璃面（基色 + 不透明度分开给，渲染层按需合成）
// ---------------------------------------------------------------------------
inline constexpr Color kDimBase = Color::FromRgb(0x040810);
inline constexpr float kDimAlpha = 0.54f;      // 遮罩默认
inline constexpr float kDimAlphaDrag = 0.62f;  // 拖拽框选态加深

inline constexpr Color kFloatBarBg = Color::FromRgb(0x0C111C);
inline constexpr float kFloatBarAlpha = 0.92f;

inline constexpr Color kDecisionBarBg = Color::FromRgb(0x0C111C);
inline constexpr float kDecisionBarAlpha = 0.94f;

inline constexpr Color kPreviewBg = Color::FromRgb(0x0A0F1A);
inline constexpr float kPreviewAlpha = 0.86f;

inline constexpr Color kToastBg = Color::FromRgb(0x0B101B);
inline constexpr float kToastAlpha = 0.95f;

inline constexpr Color kTrayMenuBg = Color::FromRgb(0xFFFFFF);
inline constexpr float kTrayMenuAlpha = 0.94f;

// 浮层内的细描边与分隔线（白色低透明度）
inline constexpr float kGlassBorderAlpha = 0.10f;
inline constexpr float kGlassDividerAlpha = 0.13f;

// 浮层文字
inline constexpr Color kGlassText = Color::FromRgb(0xE6ECFA);     // 按钮文字
inline constexpr Color kGlassTextDim = Color::FromRgb(0xEAF0FF);  // 尺寸标签
inline constexpr float kHotkeyHintAlpha = 0.50f;                  // 悬浮条热键提示
inline constexpr float kDecisionMetaAlpha = 0.60f;                // 决策条尺寸元信息

// ---------------------------------------------------------------------------
// 圆角（原型 --r-* 令牌）
// ---------------------------------------------------------------------------
inline constexpr float kRadiusXs = 6.f;
inline constexpr float kRadiusSm = 8.f;
inline constexpr float kRadiusMd = 10.f;
inline constexpr float kRadiusLg = 12.f;
inline constexpr float kRadiusXl = 16.f;
inline constexpr float kRadiusFull = 999.f;

// ---------------------------------------------------------------------------
// 字号（DIP）
// ---------------------------------------------------------------------------
inline constexpr float kFontHint = 10.f;          // 预览条头部 / 气泡键帽
inline constexpr float kFontHotkeyHint = 10.5f;   // 悬浮条热键提示
inline constexpr float kFontSizeTag = 11.5f;      // 尺寸标签
inline constexpr float kFontDecisionMeta = 12.f;  // 决策条尺寸元信息
inline constexpr float kFontBtn = 12.5f;          // 浮层按钮文字
inline constexpr float kFontMenu = 13.f;          // 托盘菜单项
inline constexpr float kFontToastTitle = 12.5f;   // Toast 标题
inline constexpr float kFontToastSub = 10.5f;     // Toast 副文
inline constexpr float kFontTitle = 13.5f;        // 窗口标题
inline constexpr float kFontKeycap = 11.f;        // 键帽文字

// ---------------------------------------------------------------------------
// 决策条
// ---------------------------------------------------------------------------
inline constexpr float kDecisionH = 44.f;
inline constexpr float kDecisionGap = 8.f;         // 优先放下方 8
inline constexpr float kDecisionInset = 10.f;      // 落入选区内时右下内缩 10
inline constexpr float kDecisionPadX = 5.f;
inline constexpr float kDecisionRadius = kRadiusLg;
inline constexpr float kDecisionBtn = 34.f;
inline constexpr float kDecisionPrimaryW = 38.f;
inline constexpr float kDecisionIcon = 18.f;
inline constexpr float kDecisionDividerH = 20.f;
inline constexpr float kDecisionBubbleH = 26.f;
inline constexpr float kDecisionBubbleGap = 10.f;

// ---------------------------------------------------------------------------
// 顶部悬浮条
// ---------------------------------------------------------------------------
inline constexpr float kFloatBarH = 40.f;
inline constexpr float kFloatBarTop = 16.f;
inline constexpr float kFloatBarRadius = kRadiusLg;
inline constexpr float kFloatBarPadX = 5.f;
inline constexpr float kFloatBtnH = 30.f;
inline constexpr float kFloatBtnPadX = 12.f;
inline constexpr float kFloatIcon = 17.f;

// ---------------------------------------------------------------------------
// 选区交互
// ---------------------------------------------------------------------------
inline constexpr float kSafe = 4.f;                  // 小于 4px 视为误触
inline constexpr float kOutlineWidth = 1.f;          // 1px 描边（外侧无光晕：验收要求无蓝色阴影）
inline constexpr float kCornerBracket = 9.f;         // 角标 9×9
inline constexpr float kCornerBracketWidth = 2.f;    // 角标线宽 2
inline constexpr float kSizeTagGap = 6.f;            // 距选区上边 6
inline constexpr float kSizeTagH = 24.f;
inline constexpr float kSizeTagPadX = 9.f;
inline constexpr float kSizeTagInsideShift = 76.f;   // 整屏时移入内部并左移 76

// ---------------------------------------------------------------------------
// 长截图预览（原型 2026-12 修订：真实长截图缩略）
// 初始缩放 = 采集区宽 × 1/3；撞到工作区边缘 4px 后锁高、等比收窄宽度；
// 四向都放不下时吸顶采集区右上角，初始宽 × 1/4，高度到采集区高 1/2 后等比缩小
// ---------------------------------------------------------------------------
inline constexpr float kPreviewRatio = 1.f / 3.f;     // 初始宽 = 采集区宽 × 1/3
inline constexpr float kPreviewInsideRatio = 1.f / 4.f;      // 四向都放不下时初始宽 = 采集区宽 × 1/4
inline constexpr float kPreviewInsideMaxHeightRatio = 0.5f;  // 内嵌档高度上限 = 采集区高 × 1/2
inline constexpr float kPreviewGap = 8.f;             // 距采集区右/左/上 8
inline constexpr float kPreviewGapBottom = 4.f;       // 预览落在采集区下方时 4
inline constexpr float kPreviewEdge = 4.f;            // 工作区边缘安全距
inline constexpr float kPreviewMinH = 60.f;           // 该方向至少留这么高才可用
inline constexpr float kPreviewMinW = 24.f;           // 极长图时宽度下限
inline constexpr float kPreviewRadius = 9.f;
inline constexpr float kPreviewInset = 1.f;           // 内容内缩 1
inline constexpr float kPreviewBorderAlpha = 0.16f;
inline constexpr float kPreviewBgAlpha = 0.74f;
inline constexpr float kPreviewSafe = 8.f;            // 尺寸标签等内缩沿用（旧令牌）
inline constexpr Color kSelBoxBorder = Color::FromRgb(0x5A8CFF);
inline constexpr float kSelBoxBorderAlpha = 0.92f;
inline constexpr Color kSelBoxFill = Color::FromRgb(0x7AA6FF);
inline constexpr float kSelBoxFillAlpha = 0.10f;
inline constexpr float kSelBoxMinH = 3.f;
inline constexpr float kPreviewShadowAlpha = 0.46f;

// ---------------------------------------------------------------------------
// 长截图采集区横幅（原型 .lf-banner）：常态引导与异常告警共用
// ---------------------------------------------------------------------------
inline constexpr float kBannerH = 32.f;
inline constexpr float kBannerTopInset = 8.f;
inline constexpr float kBannerRadius = kRadiusMd;
inline constexpr float kBannerPadX = 13.f;
inline constexpr float kBannerIcon = 15.f;
inline constexpr float kBannerIconGap = 8.f;
inline constexpr float kBannerWidthPad = 16.f;        // 宽度 ≤ 采集区宽 − 16
inline constexpr float kBannerFont = 11.5f;
inline constexpr int kBannerAutoHideMs = 3000;
inline constexpr Color kBannerText = Color::FromRgb(0xD8E4FF);
inline constexpr Color kBannerWarnText = Color::FromRgb(0xFDE2A8);
inline constexpr Color kBannerBg = Color::FromRgb(0x090E1A);
inline constexpr float kBannerBgAlpha = 0.90f;
inline constexpr Color kBannerWarnBg = Color::FromRgb(0x1A1105);
inline constexpr float kBannerWarnBgAlpha = 0.94f;
inline constexpr Color kBannerBorder = Color::FromRgb(0x7AA6FF);
inline constexpr float kBannerBorderAlpha = 0.34f;
inline constexpr float kBannerWarnBorderAlpha = 0.52f;

// 决策条「长截图」标识（原型 .db-label）：高 26、左右内边距 11、圆点 6 + 间距 7
inline constexpr Color kPillDot = Color::FromRgb(0x7AA6FF);
inline constexpr Color kPillText = Color::FromRgb(0xC7DAFF);
inline constexpr float kPillLabelH = 26.f;
inline constexpr float kPillPadX = 11.f;
inline constexpr float kPillDotSize = 6.f;
inline constexpr float kPillDotGap = 7.f;
inline constexpr float kPillMarginLeft = 3.f;
inline constexpr float kPillMarginRight = 4.f;
inline constexpr float kPillFont = 11.5f;
inline constexpr float kPillBgAlpha = 0.20f;
inline constexpr float kPillBorderAlpha = 0.45f;
// 告警色（横幅图标/边框共用）
inline constexpr Color kWarnColor = Color::FromRgb(0xF59E0B);

// ---------------------------------------------------------------------------
// 托盘菜单
// ---------------------------------------------------------------------------
inline constexpr float kMenuW = 226.f;
inline constexpr float kMenuItemH = 36.f;
inline constexpr float kMenuPad = 7.f;
inline constexpr float kMenuRadius = kRadiusLg;
inline constexpr float kMenuIcon = 17.f;
inline constexpr float kMenuCheck = 16.f;
inline constexpr float kMenuSepMargin = 5.f;
inline constexpr float kMenuSepH = 1.f;
inline constexpr float kMenuHeadMark = 22.f;      // .tm-head 应用标记
inline constexpr float kMenuHeadMarkRadius = 7.f;
inline constexpr float kMenuHeadPadTop = 6.f;     // .tm-head padding 6px 8px 10px
inline constexpr float kMenuHeadPadBottom = 10.f;
inline constexpr float kMenuHeadMarginBottom = 5.f;
inline constexpr float kMenuItemPadX = 9.f;       // .tm-item padding 0 9px
inline constexpr float kMenuItemGap = 10.f;       // .tm-item gap:10px
inline constexpr float kMenuAnchorRight = 12.f;   // 菜单右缘距工作区右缘
inline constexpr float kMenuAnchorGap = 8.f;      // 菜单下缘距任务栏上缘
inline constexpr float kFontMenuHead = 13.f;      // .tm-head b

// 菜单配色（原型 .tm-item / .tm-item:hover / 退出项）
inline constexpr Color kMenuText = Color::FromRgb(0x2A3345);
inline constexpr Color kMenuIconInk = Color::FromRgb(0x6B7688);
inline constexpr Color kMenuDangerInk = Color::FromRgb(0xB42318);

// ---------------------------------------------------------------------------
// 设置窗
// ---------------------------------------------------------------------------
inline constexpr float kSettingsW = 620.f;  // 原型实渲染 620（规格表写 600，以渲染为准）
inline constexpr float kSettingsTitleH = 44.f;
inline constexpr float kSettingsBodyPadX = 22.f;
inline constexpr float kSettingsBodyPadBottom = 8.f;
inline constexpr float kSettingsFootH = 56.f;
inline constexpr float kSettingsRadius = kRadiusXl;
// PRD §7.7 写 84%、原型 .settings 写 max-height:90%，取中间值并在超限时改为滚动
inline constexpr float kSettingsMaxHeightRatio = 0.86f;

// 分组（.set-sec / .pane-t / .pane-d）
inline constexpr float kSectionPadTop = 12.f;
inline constexpr float kSectionPadBottom = 8.f;
inline constexpr float kSectionPadBottomLast = 2.f;
inline constexpr float kPaneTitleH = 18.f;
inline constexpr float kPaneDescGapTop = 5.f;
inline constexpr float kPaneDescGapBottom = 2.f;
inline constexpr float kPaneDescLineH = 18.f;
inline constexpr int kPaneDescLines = 2;  // 快捷键组的说明文案在 576px 宽下固定两行
inline constexpr float kPaneBadgePadX = 5.f;
inline constexpr float kPaneBadgeH = 15.f;

// 行（.row）：min-height 44、上下 padding 7
inline constexpr float kSettingsRowMinH = 44.f;
inline constexpr float kSettingsRowPadY = 7.f;
inline constexpr float kSettingsRowGap = 16.f;
inline constexpr float kRowTitleGap = 3.f;   // .row-l b 与 span 的间距
inline constexpr float kRowTitleLineH = 17.f;
inline constexpr float kRowSubLineH = 16.f;

// 控件
inline constexpr float kHotkeyFieldW = 172.f;   // .hkfield min-width
inline constexpr float kHotkeyFieldH = 34.f;
inline constexpr float kHotkeyFieldPadX = 10.f;  // .hkfield padding 0 10px
inline constexpr float kKeycapPadY = 2.f;
inline constexpr float kKeycapGap = 4.f;
inline constexpr float kKeycapMinW = 22.f;
inline constexpr float kKeycapRadius = 5.f;
inline constexpr float kSegPad = 3.f;
inline constexpr float kSegItemPadX = 15.f;
inline constexpr float kSegItemRadius = 7.f;
inline constexpr float kSegGap = 2.f;
inline constexpr float kInputW = 150.f;         // style="width:150px"
inline constexpr float kInputH = 32.f;
inline constexpr float kInputPadX = 10.f;
inline constexpr float kFnameCardH = 40.f;
inline constexpr float kFnameCardGapTop = 8.f;
inline constexpr float kFnameCardPadX = 12.f;
// 行下方的校验提示（原型 .err-tip / .ok-tip）：图标 13 + 间距 6、单行 18、与上一行隔 8
inline constexpr float kSettingsTipIcon = 13.f;
inline constexpr float kSettingsTipGapTop = 8.f;
inline constexpr float kSettingsTipGap = 6.f;
inline constexpr float kSettingsTipH = 18.f;
inline constexpr float kCloseButtonSize = 30.f;
inline constexpr float kTitlePadLeft = 18.f;
inline constexpr float kTitlePadRight = 10.f;
inline constexpr float kTitleIcon = 16.f;
inline constexpr float kTitleIconGap = 8.f;

// 设置页字体（.pane-t 13 / .row-l b 12.5 / span 11 / .pane-d 11.5 / .badge-n 9.5 / .seg 12）
inline constexpr float kFontSettingsSection = 13.f;
inline constexpr float kFontSettingsRow = 12.5f;
inline constexpr float kFontSettingsSub = 11.f;
inline constexpr float kFontSettingsDesc = 11.5f;
inline constexpr float kFontSettingsBadge = 9.5f;
inline constexpr float kFontSegItem = 12.f;
inline constexpr float kFontFnameLabel = 10.f;
inline constexpr float kFontFnameValue = 12.5f;

// 设置页配色（原型 .row 分隔线 / .toggle 关闭态 / 错误与成功文案）
inline constexpr Color kRowLine = Color::FromRgb(0xF2F4F8);
inline constexpr Color kToggleOff = Color::FromRgb(0xCFD6E2);
inline constexpr Color kDangerLine = Color::FromRgb(0xF9B6B6);  // .hkfield.err / .input.err 边框
inline constexpr Color kDangerText = Color::FromRgb(0xD92D20);
inline constexpr Color kOkText = Color::FromRgb(0x087443);
inline constexpr Color kFnameCardBg = Color::FromRgb(0xF7F9FC);
inline constexpr Color kKeycapBg = Color::FromRgb(0xFAFBFD);

// ---------------------------------------------------------------------------
// Toast
// ---------------------------------------------------------------------------
inline constexpr float kToastMinW = 268.f;
inline constexpr float kToastPadX = 14.f;
inline constexpr float kToastPadY = 12.f;
inline constexpr float kToastRight = 16.f;
inline constexpr float kToastBottom = 52.f;
inline constexpr float kToastRadius = kRadiusLg;
inline constexpr float kToastIcon = 26.f;
inline constexpr float kToastProgressH = 2.f;
inline constexpr int kToastDurationMs = 3000;

// ---------------------------------------------------------------------------
// 对话框（原型 P08 快捷键冲突，T1.16）
// ---------------------------------------------------------------------------
inline constexpr Color kWarnLine = Color::FromRgb(0xFBE0AE);  // .dlg-ico 边框
inline constexpr Color kWarnInk = Color::FromRgb(0xB54708);   // .dlg-ico 图标色
inline constexpr float kDialogW = 444.f;                      // .dialog{width:444px}
inline constexpr float kDialogTitleH = 46.f;                  // .wb-title{height:46px}
inline constexpr float kDialogFootH = 60.f;                   // .wb-foot{min-height:60px}
inline constexpr float kDialogPad = 22.f;                     // .dlg-body{padding:22px 22px 6px}
inline constexpr float kDialogIcon = 38.f;                    // .dlg-ico{38×38}
inline constexpr float kDialogGap = 14.f;                     // .dlg-body{gap:14px}
inline constexpr float kFontDialogBody = 12.f;                // .dlg-txt p
inline constexpr float kFontDialogNote = 11.5f;               // .wb-note
inline constexpr float kFontKeycapSmall = 10.f;               // .dlg-txt .kbd i

// ---------------------------------------------------------------------------
// 设置页控件
// ---------------------------------------------------------------------------
inline constexpr float kKeycapH = 34.f;
inline constexpr float kKeycapPadX = 10.f;
inline constexpr float kSegH = 32.f;
inline constexpr float kSegItemH = 26.f;
inline constexpr float kToggleW = 40.f;
inline constexpr float kToggleH = 22.f;
inline constexpr float kToggleKnob = 18.f;
inline constexpr float kButtonH = 32.f;
inline constexpr float kButtonPadX = 16.f;

// ---------------------------------------------------------------------------
// 动效：原型 --d1/--d2/--d3 与 --ease / --ease-spring
// ---------------------------------------------------------------------------
struct CubicBezier {
  float x1 = 0.f;
  float y1 = 0.f;
  float x2 = 1.f;
  float y2 = 1.f;
};

inline constexpr CubicBezier kEase{0.2f, 0.f, 0.f, 1.f};
inline constexpr CubicBezier kEaseSpring{0.34f, 1.4f, 0.64f, 1.f};

inline constexpr int kDurationFastMs = 120;  // hover / 按下
inline constexpr int kDurationBaseMs = 180;  // 浮层出现
inline constexpr int kDurationSlowMs = 240;  // 窗口 / Toast 出现

// ---------------------------------------------------------------------------
// DPI 换算：几何真值是物理像素，布局常量按 DIP 书写（实施计划 D5）
// ---------------------------------------------------------------------------
inline constexpr uint32_t kDpi100 = 96;
inline constexpr uint32_t kDpi125 = 120;
inline constexpr uint32_t kDpi150 = 144;
inline constexpr uint32_t kDpi200 = 192;

inline constexpr float ScaleFactor(uint32_t dpi) {
  return static_cast<float>(dpi) / static_cast<float>(kDpi100);
}

// DIP → 物理像素（不取整，供需要亚像素的绘制使用）
inline constexpr float Scale(float dip, uint32_t dpi) { return dip * ScaleFactor(dpi); }

// 物理像素 → DIP
inline constexpr float Dip(float px, uint32_t dpi) {
  return px / (static_cast<float>(dpi) / static_cast<float>(kDpi100));
}

// DIP → 物理像素整数，四舍五入；负值远离零取整（副屏在主屏左上时不会越界）
inline constexpr int RoundToPx(float dip, uint32_t dpi) {
  const float scaled = Scale(dip, dpi);
  return static_cast<int>(scaled >= 0.f ? scaled + 0.5f : scaled - 0.5f);
}

}  // namespace xcap::tok