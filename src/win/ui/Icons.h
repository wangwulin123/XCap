// 24 网格矢量图标：决策条与悬浮条的按钮图标（实施计划 T1.5a）
//
// 路径逐条取自产品原型 docs/XCap-原型-v2-2026-11-29.html 的 inline SVG
// （截图/长截图 L1018-L1023、决策条四键 L1115-L1127）：视图框统一 24×24、
// 线段圆头、描边宽度保留原型的 stroke-width。
//
// 为什么不用 DrawGeometry/DrawLine：D2D 在 DC 渲染目标上的描边原语实测不落像素
// （实施计划"关键坑"第 1 条），所以这里把描边 Widen 成填充几何再 FillGeometry。
#pragma once

#include <string>

#include "DesignTokens.h"
#include "ui/D2DRenderer.h"

namespace xcap {

enum class IconId {
  Unknown = 0,
  Capture,   // 四角取景框：截图
  LongShot,  // 竖幅 + 下箭头：长截图
  Save,      // 向下的下载箭头：保存
  Cancel,    // ×：取消
  Confirm,   // ✓：确认/复制
  ToNormal,  // 取景框（同 Capture）：长截图决策条的「普通截图」，原型 L1115
  Folder,    // 文件夹：托盘菜单「打开截图文件夹」，原型 L1154
  Settings,  // 齿轮：托盘菜单「设置」，原型 L1159
  AutoStart, // 火箭：托盘菜单「开机自启」，原型 L1164
  Exit,      // 门 + 右箭头：托盘菜单「退出」，原型 L1170
  Check,     // ✓ 粗描边：菜单勾选标记，原型 L1191
  BrandMark, // 双折角标记：菜单头部应用图标，原型 L1138
  ChevronDown, // 向下 chevron：长截图引导卡底部提示，原型 L1107
};

inline constexpr int kIconCount = 13;

// 按序号取图标（0..kIconCount-1）；越界返回 Unknown，供测试穷举
IconId IconIdAt(int index);

// 图标名 ↔ 图标。未知名字返回 Unknown：调用方据此跳过绘制，不崩。
IconId IconFromName(const std::wstring& name);
const wchar_t* IconName(IconId id);

// 在物理像素坐标 (x, y) 处画 sizePx 见方的图标（24 网格等比缩放）。
// 返回 false 表示图标未知或渲染器未就绪，此时不产生任何像素。
bool DrawIcon(D2DRenderer& renderer, IconId id, float x, float y, float sizePx, tok::Color color);

}  // namespace xcap
