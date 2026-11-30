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

}  // namespace xcap::tok
