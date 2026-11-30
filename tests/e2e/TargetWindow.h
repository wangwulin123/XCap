// E2E 目标窗口：内容完全确定（色带 + 网格 + 行号），支持滚轮滚动并上报偏移（实施计划 T0.8b）
#pragma once

#include <windows.h>

namespace xcap {

class TargetWindow {
 public:
  struct Options {
    int width = 800;
    int height = 600;
    int contentHeight = 4000;  // 可滚动内容总高
    COLORREF background = RGB(255, 255, 255);
    bool solid = false;        // true = 只填充背景色（像素比对用）
  };

  TargetWindow() = default;
  ~TargetWindow();

  TargetWindow(const TargetWindow&) = delete;
  TargetWindow& operator=(const TargetWindow&) = delete;

  bool Create(HINSTANCE instance, const Options& options, const wchar_t* title = L"XCap Target");
  void Destroy();

  HWND hwnd() const { return hwnd_; }
  bool IsVisible() const;
  int scrollOffset() const { return scrollOffset_; }
  void SetScrollOffset(int offset);

  // 滚轮事件：一"格"(WHEEL_DELTA=120) 对应 scrollStep 像素
  int scrollStep() const { return scrollStep_; }

  static const wchar_t* ClassName();

 private:
  static LRESULT CALLBACK WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  LRESULT HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  void Paint(HDC dc, const RECT& client);

  HWND hwnd_ = nullptr;
  int scrollOffset_ = 0;
  int scrollStep_ = 40;
  int contentHeight_ = 4000;
  int width_ = 800;
  int height_ = 600;
  COLORREF background_ = RGB(255, 255, 255);
  bool solid_ = false;
};

}  // namespace xcap

