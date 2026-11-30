// 长截图 HUD（实施计划 T2.4c）：引导卡与状态提示。
// 两者都是纯展示的分层窗：不吃点击（HTTRANSPARENT），置顶不抢焦点。
// 之所以不做进遮罩：长截图时遮罩对采集区挖洞露出实时内容，洞里的东西画不出来。
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>

#include "DesignTokens.h"
#include "capture/DpiHelper.h"
#include "session.h"
#include "ui/D2DRenderer.h"

namespace xcap {

// 分层窗共用的一块 32 位 DIB 表面（GuideCard 与 StatePill 都是纯展示窗）
struct HudSurface {
  HDC dc = nullptr;
  HBITMAP bitmap = nullptr;
  HGDIOBJ oldBitmap = nullptr;
  uint32_t* bits = nullptr;
  int width = 0;
  int height = 0;

  HudSurface() = default;
  ~HudSurface();
  HudSurface(const HudSurface&) = delete;
  HudSurface& operator=(const HudSurface&) = delete;
  bool Ensure(int w, int h);
  void Release();
};

// 引导卡：采集区中央，首帧抓取后消失（本次会话只出现一次）
class GuideCard {
 public:
  GuideCard() = default;
  ~GuideCard();

  GuideCard(const GuideCard&) = delete;
  GuideCard& operator=(const GuideCard&) = delete;

  bool Create(HINSTANCE instance, D2DRenderer* renderer);
  void Show(const MonitorInfo& anchorMonitor, const Rect& capturePhysical);
  void Hide();
  bool IsVisible() const { return visible_; }
  const Rect& physicalRect() const { return windowRect_; }
  HWND hwnd() const { return hwnd_; }

  // 文案逐字对齐原型（L1105-L1108）
  static const wchar_t* Title();
  static const wchar_t* Subtitle();

 private:
  static LRESULT CALLBACK WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  void Paint();

  HWND hwnd_ = nullptr;
  D2DRenderer* renderer_ = nullptr;
  MonitorInfo monitor_;
  Rect windowRect_;
  bool visible_ = false;
  HudSurface surface_;
};

enum class PillKind { Info = 0, Warn };

// 状态提示：采集区顶部居中的胶囊（已到末尾 / 超长 / 拼接中断）
class StatePill {
 public:
  StatePill() = default;
  ~StatePill();

  StatePill(const StatePill&) = delete;
  StatePill& operator=(const StatePill&) = delete;

  bool Create(HINSTANCE instance, D2DRenderer* renderer);
  void Show(const MonitorInfo& anchorMonitor, const Rect& capturePhysical, const std::wstring& text,
            PillKind kind = PillKind::Info);
  void Hide();
  bool IsVisible() const { return visible_; }
  const Rect& physicalRect() const { return windowRect_; }
  const std::wstring& text() const { return text_; }
  PillKind kind() const { return kind_; }
  HWND hwnd() const { return hwnd_; }

 private:
  static LRESULT CALLBACK WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  void Paint();

  HWND hwnd_ = nullptr;
  D2DRenderer* renderer_ = nullptr;
  MonitorInfo monitor_;
  Rect windowRect_;
  std::wstring text_;
  PillKind kind_ = PillKind::Info;
  bool visible_ = false;
  HudSurface surface_;
};

}  // namespace xcap
