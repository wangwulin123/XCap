// 设置窗骨架（T3.2a）：真窗几何、居中、关闭按钮命中。
// 后续小任务（录制器 / 开关与分段 / 前缀与示例 / 即时落盘）都在这个骨架上加交互。
#include "TestRunner.h"

#include <windows.h>

#include <cmath>

#include "capture/MonitorManager.h"
#include "ui/D2DRenderer.h"
#include "ui/SettingsWindow.h"

namespace {

xcap::SettingsViewState SampleState() {
  xcap::SettingsViewState state;
  state.hotkey = L"Ctrl+Shift+A";
  state.autoStart = true;
  state.format = xcap::SaveFormat::Jpg;
  state.prefix = L"截图";
  state.suffix = xcap::SuffixMode::Sequence;
  state.example = L"截图_0001.jpg";
  return state;
}

}  // namespace

TEST(settings_window_opens_centered_with_layout_size) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));

  xcap::SettingsWindow window;
  ASSERT_TRUE(window.Create(::GetModuleHandleW(nullptr), &renderer));
  EXPECT_FALSE(window.IsVisible());

  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  window.Show(monitor, SampleState());
  EXPECT_TRUE(window.IsVisible());
  EXPECT_TRUE(::IsWindowVisible(window.hwnd()) != FALSE);

  const xcap::RectF workArea = xcap::PhysicalToDip(monitor.physicalWork, monitor);
  const float maxHeight = workArea.h * xcap::tok::kSettingsMaxHeightRatio;
  const float expectedHeight = std::min(window.layout().height, maxHeight);

  const xcap::RectF rect = window.physicalRect();
  const uint32_t dpi = static_cast<uint32_t>(monitor.scale * 96.f + 0.5f);
  EXPECT_TRUE(rect.w == xcap::tok::RoundToPx(xcap::tok::kSettingsW, dpi));
  // 高度按 DIP 内容累加后换算成物理像素；两次取整（窗口上/下边缘）可能差 1px
  EXPECT_TRUE(std::abs(static_cast<int>(rect.h) - xcap::tok::RoundToPx(expectedHeight, dpi)) <= 1);
  // 工作区内水平/垂直居中（±2px 取整误差）
  EXPECT_TRUE(std::abs((rect.x - static_cast<float>(monitor.physicalWork.x)) -
                       ((monitor.physicalWork.w - rect.w) / 2.f)) <= 2.f);
  EXPECT_TRUE(std::abs((rect.y - static_cast<float>(monitor.physicalWork.y)) -
                       ((monitor.physicalWork.h - rect.h) / 2.f)) <= 2.f);

  window.Hide();
  EXPECT_FALSE(window.IsVisible());
}

TEST(settings_window_close_button_hits_inside_window) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  xcap::SettingsWindow window;
  ASSERT_TRUE(window.Create(::GetModuleHandleW(nullptr), &renderer));
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  window.Show(monitor, SampleState());

  const xcap::RectF windowRect = window.physicalRect();
  const xcap::Rect close = window.CloseButtonRectForTest();
  // 关闭按钮必须落在窗口右上角内（30×30、右边距 10、标题栏内居中）
  EXPECT_TRUE(close.w > 0 && close.h > 0);
  EXPECT_TRUE(close.x > static_cast<int>(windowRect.x) &&
              close.x + close.w <= static_cast<int>(windowRect.x + windowRect.w));
  EXPECT_TRUE(close.y >= static_cast<int>(windowRect.y) &&
              close.y + close.h <= static_cast<int>(windowRect.y + windowRect.h));

  bool closed = false;
  window.SetOnClose([&closed]() { closed = true; });
  const LPARAM at = MAKELPARAM(close.x - static_cast<int>(windowRect.x) + close.w / 2,
                               close.y - static_cast<int>(windowRect.y) + close.h / 2);
  ::SendMessageW(window.hwnd(), WM_LBUTTONUP, 0, at);
  EXPECT_TRUE(closed);
  EXPECT_FALSE(window.IsVisible());
}

TEST(settings_window_exposes_control_rects_for_tests) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  xcap::SettingsWindow window;
  ASSERT_TRUE(window.Create(::GetModuleHandleW(nullptr), &renderer));
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  window.Show(monitor, SampleState());

  const xcap::RectF layoutWidth = window.physicalRect();
  struct Expect {
    int section;
    int row;
  };
  const Expect expects[] = {{0, 0}, {1, 0}, {1, 1}, {2, 0}, {2, 1}};
  for (const Expect& item : expects) {
    const xcap::Rect rect = window.ControlRectForTest(item.section, item.row);
    EXPECT_TRUE(rect.w > 0 && rect.h > 0);
    // 控件都在窗口内，且右缘贴齐正文右缘（右侧留 22 DIP 的内边距）
    EXPECT_TRUE(rect.x + rect.w <= static_cast<int>(layoutWidth.x + layoutWidth.w));
    const xcap::RectF body = window.layout().body;
    const int expectedRight =
        static_cast<int>(layoutWidth.x) +
        xcap::tok::RoundToPx(body.x + body.w, static_cast<uint32_t>(monitor.scale * 96.f + 0.5f));
    EXPECT_TRUE(std::abs((rect.x + rect.w) - expectedRight) <= 1);
  }
  // 越界索引不返回垃圾矩形
  EXPECT_TRUE(window.ControlRectForTest(5, 0).w == 0);
  EXPECT_TRUE(window.ControlRectForTest(0, 3).w == 0);

  window.Hide();
}
