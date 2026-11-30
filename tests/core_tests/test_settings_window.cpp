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

namespace {

// 在窗口客户区里点某个屏幕坐标（真实消息路径）
void ClickAt(xcap::SettingsWindow& window, int screenX, int screenY) {
  const xcap::RectF origin = window.physicalRect();
  const LPARAM at =
      MAKELPARAM(screenX - static_cast<int>(origin.x), screenY - static_cast<int>(origin.y));
  ::SendMessageW(window.hwnd(), WM_LBUTTONUP, 0, at);
}

int CenterX(const xcap::Rect& rect) { return rect.x + rect.w / 2; }
int CenterY(const xcap::Rect& rect) { return rect.y + rect.h / 2; }

}  // namespace

// 开关与分段控件：点击即改状态并回调（落库见 T3.2e）
TEST(settings_toggle_and_segments_change_state) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  xcap::SettingsWindow window;
  ASSERT_TRUE(window.Create(::GetModuleHandleW(nullptr), &renderer));
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  window.Show(monitor, SampleState());  // 初始：自启开、JPG、数字自增

  bool autoStartValue = true;
  bool autoStartFired = false;
  xcap::SaveFormat formatValue = xcap::SaveFormat::Jpg;
  bool formatFired = false;
  xcap::SuffixMode suffixValue = xcap::SuffixMode::Sequence;
  bool suffixFired = false;
  window.SetOnAutoStartToggled([&](bool value) {
    autoStartValue = value;
    autoStartFired = true;
  });
  window.SetOnFormatChanged([&](xcap::SaveFormat value) {
    formatValue = value;
    formatFired = true;
  });
  window.SetOnSuffixChanged([&](xcap::SuffixMode value) {
    suffixValue = value;
    suffixFired = true;
  });

  // 开关：开 → 关
  const xcap::Rect toggle = window.ControlRectForTest(1, 0);
  ClickAt(window, CenterX(toggle), CenterY(toggle));
  EXPECT_TRUE(autoStartFired);
  EXPECT_FALSE(autoStartValue);
  EXPECT_FALSE(window.viewState().autoStart);

  // 保存格式：JPG → PNG（点左半格）
  const xcap::Rect format = window.ControlRectForTest(1, 1);
  ClickAt(window, format.x + format.w / 4, CenterY(format));
  EXPECT_TRUE(formatFired);
  EXPECT_TRUE(formatValue == xcap::SaveFormat::Png);
  EXPECT_TRUE(window.viewState().format == xcap::SaveFormat::Png);

  // 后缀：数字自增 → 日期（点左半格）
  const xcap::Rect suffix = window.ControlRectForTest(2, 1);
  ClickAt(window, suffix.x + suffix.w / 4, CenterY(suffix));
  EXPECT_TRUE(suffixFired);
  EXPECT_TRUE(suffixValue == xcap::SuffixMode::Date);
  EXPECT_TRUE(window.viewState().suffix == xcap::SuffixMode::Date);

  // 再点右半格切回去（验证不是单向）
  ClickAt(window, suffix.x + suffix.w * 3 / 4, CenterY(suffix));
  EXPECT_TRUE(window.viewState().suffix == xcap::SuffixMode::Sequence);

  // 点「恢复默认」按钮：回调触发
  bool resetFired = false;
  window.SetOnResetDefaults([&resetFired]() { resetFired = true; });
  const xcap::Rect reset = window.ResetButtonRectForTest();
  ClickAt(window, CenterX(reset), CenterY(reset));
  EXPECT_TRUE(resetFired);

  window.Hide();
}

// 前缀输入：非法字符当场红框，失焦清洗回退默认；示例随前缀/后缀/格式实时联动
TEST(settings_prefix_edit_validates_and_example_follows) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  xcap::SettingsWindow window;
  ASSERT_TRUE(window.Create(::GetModuleHandleW(nullptr), &renderer));
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  window.Show(monitor, SampleState());  // 截图 / JPG / 数字自增

  HWND edit = window.prefixEditForTest();
  ASSERT_TRUE(edit != nullptr);
  wchar_t buffer[64]{};
  ::GetWindowTextW(edit, buffer, 64);
  EXPECT_TRUE(std::wstring(buffer) == L"截图");

  // 中文可输入：示例跟着前缀走（自增模式下是 _0001）
  ::SetWindowTextW(edit, L"");
  ::SendMessageW(edit, WM_CHAR, L'照', 0);
  ::SendMessageW(edit, WM_CHAR, L'片', 0);
  EXPECT_FALSE(window.prefixInvalid());
  EXPECT_TRUE(window.viewState().prefix == L"照片");
  EXPECT_TRUE(window.viewState().example == L"照片_0001.jpg");
  EXPECT_TRUE(window.layout().sections[2].tip.w == 0.f);

  // 非法字符：红框 + 错误提示行（窗口变高 26），状态保留用户输入
  ::SendMessageW(edit, WM_CHAR, L'/', 0);
  EXPECT_TRUE(window.prefixInvalid());
  EXPECT_TRUE(window.layout().sections[2].tip.w > 0.f);
  EXPECT_TRUE(window.viewState().prefix == L"照片/");

  // 失焦兜底：非法 → 回退默认「截图」，提示消失；
  // 清洗结果与已落库值相同，就不回调上层（避免无意义的写盘）
  std::wstring committed;
  bool commitFired = false;
  window.SetOnPrefixCommitted([&](const std::wstring& text) {
    committed = text;
    commitFired = true;
  });
  ::SendMessageW(window.hwnd(), WM_COMMAND,
                 MAKEWPARAM(::GetDlgCtrlID(edit), EN_KILLFOCUS), reinterpret_cast<LPARAM>(edit));
  EXPECT_FALSE(window.prefixInvalid());
  EXPECT_TRUE(window.layout().sections[2].tip.w == 0.f);
  EXPECT_TRUE(window.viewState().prefix == L"截图");
  EXPECT_FALSE(commitFired);
  ::GetWindowTextW(edit, buffer, 64);
  EXPECT_TRUE(std::wstring(buffer) == L"截图");
  EXPECT_TRUE(window.viewState().example == L"截图_0001.jpg");

  // 真实的改名：失焦时定稿并交回上层落库
  ::SetWindowTextW(edit, L"");
  ::SendMessageW(edit, WM_CHAR, L'工', 0);
  ::SendMessageW(edit, WM_CHAR, L'作', 0);
  ::SendMessageW(window.hwnd(), WM_COMMAND,
                 MAKEWPARAM(::GetDlgCtrlID(edit), EN_KILLFOCUS), reinterpret_cast<LPARAM>(edit));
  EXPECT_TRUE(commitFired);
  EXPECT_TRUE(committed == L"工作");
  EXPECT_TRUE(window.viewState().prefix == L"工作");
  EXPECT_TRUE(window.viewState().example == L"工作_0001.jpg");

  // 示例随保存格式与后缀方式实时变化
  const xcap::Rect format = window.ControlRectForTest(1, 1);
  ClickAt(window, format.x + format.w / 4, CenterY(format));  // JPG → PNG
  EXPECT_TRUE(window.viewState().format == xcap::SaveFormat::Png);
  EXPECT_TRUE(window.viewState().example == L"工作_0001.png");
  const xcap::Rect suffix = window.ControlRectForTest(2, 1);
  ClickAt(window, suffix.x + suffix.w / 4, CenterY(suffix));  // 数字自增 → 日期
  const std::wstring dated = window.viewState().example;
  EXPECT_TRUE(dated.rfind(L"工作_", 0) == 0);
  EXPECT_TRUE(dated.size() == 2 + 1 + 15 + 4);  // 前缀_ + 20261129_173512 + .png
  EXPECT_TRUE(dated.substr(dated.size() - 4) == L".png");
  ClickAt(window, suffix.x + suffix.w * 3 / 4, CenterY(suffix));  // 切回数字自增
  EXPECT_TRUE(window.viewState().example == L"工作_0001.png");

  window.Hide();
}

// 关闭设置窗时也要定稿：Hide 不换焦点，EDIT 收不到 EN_KILLFOCUS（真机验收：改完前缀直接
// 关闭窗口，重开回弹成默认值），所以由 Hide 自己提交一次
TEST(settings_prefix_commits_when_window_hides) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  xcap::SettingsWindow window;
  ASSERT_TRUE(window.Create(::GetModuleHandleW(nullptr), &renderer));
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  window.Show(monitor, SampleState());

  HWND edit = window.prefixEditForTest();
  ASSERT_TRUE(edit != nullptr);
  std::wstring committed;
  int commitCount = 0;
  window.SetOnPrefixCommitted([&](const std::wstring& text) {
    committed = text;
    ++commitCount;
  });

  ::SetWindowTextW(edit, L"");
  ::SendMessageW(edit, WM_CHAR, L'工', 0);
  ::SendMessageW(edit, WM_CHAR, L'作', 0);
  EXPECT_TRUE(commitCount == 0);  // 输入过程中不落库
  EXPECT_TRUE(window.viewState().prefix == L"工作");

  window.Hide();
  EXPECT_TRUE(commitCount == 1);
  EXPECT_TRUE(committed == L"工作");
  EXPECT_TRUE(window.viewState().prefix == L"工作");
  EXPECT_TRUE(window.viewState().example == L"工作_0001.jpg");

  // 用落库值重开：输入框不回弹默认值
  xcap::SettingsViewState next = window.viewState();
  window.Show(monitor, next);
  wchar_t buffer[64]{};
  ::GetWindowTextW(window.prefixEditForTest(), buffer, 64);
  EXPECT_TRUE(std::wstring(buffer) == L"工作");
  // 未改动直接关闭：不重复回调
  window.Hide();
  EXPECT_TRUE(commitCount == 1);
  EXPECT_TRUE(committed == L"工作");
}

// 焦点抢回：点过名称前缀输入框后再点快捷键框，键盘焦点必须回到父窗，
// 否则组合键继续打进 EDIT，录制什么都收不到（真机验收）
TEST(settings_hotkey_recording_takes_focus_from_prefix_edit) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  xcap::SettingsWindow window;
  ASSERT_TRUE(window.Create(::GetModuleHandleW(nullptr), &renderer));
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  window.Show(monitor, SampleState());

  HWND edit = window.prefixEditForTest();
  ASSERT_TRUE(edit != nullptr);
  ::SetFocus(edit);
  ASSERT_TRUE(::GetFocus() == edit);

  // 点父窗任意位置：焦点离开 EDIT
  ::SendMessageW(window.hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 20));
  EXPECT_TRUE(::GetFocus() == window.hwnd());

  // 再点快捷键框：进入录制且焦点在父窗（组合键才收得到）
  ::SetFocus(edit);
  ASSERT_TRUE(::GetFocus() == edit);
  const xcap::Rect field = window.ControlRectForTest(0, 0);
  ClickAt(window, CenterX(field), CenterY(field));
  EXPECT_TRUE(window.IsRecording());
  EXPECT_TRUE(::GetFocus() == window.hwnd());

  window.Hide();
}

// 录制：点框进入录制 → 缺修饰键的单键红框提示且不改原组合
TEST(settings_hotkey_recording_rejects_single_key) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  xcap::SettingsWindow window;
  ASSERT_TRUE(window.Create(::GetModuleHandleW(nullptr), &renderer));
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  window.Show(monitor, SampleState());
  EXPECT_FALSE(window.IsRecording());

  const xcap::Rect field = window.ControlRectForTest(0, 0);
  ClickAt(window, CenterX(field), CenterY(field));
  EXPECT_TRUE(window.IsRecording());

  ::SendMessageW(window.hwnd(), WM_KEYDOWN, 'B', 0);
  ::SendMessageW(window.hwnd(), WM_KEYUP, 'B', 0);
  EXPECT_FALSE(window.IsRecording());
  EXPECT_TRUE(window.HasRecordError());
  // 原组合保持不变（不落库）
  EXPECT_TRUE(window.hotkeyText() == L"Ctrl+Shift+A");
  // 红框提示行出现，窗口随之变高
  EXPECT_TRUE(window.layout().sections[0].tip.w > 0.f);
  EXPECT_TRUE(window.hotkeyText() == L"Ctrl+Shift+A");

  window.Hide();
}

// 录制：Ctrl+B → 键帽换成 Ctrl+B，提示行为绿色"已录制"，并回调上层
TEST(settings_hotkey_recording_accepts_combination) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  xcap::SettingsWindow window;
  ASSERT_TRUE(window.Create(::GetModuleHandleW(nullptr), &renderer));
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  window.Show(monitor, SampleState());

  std::wstring recorded;
  window.SetOnHotkeyRecorded([&recorded](const std::wstring& text) {
    recorded = text;
    return true;
  });

  const xcap::Rect field = window.ControlRectForTest(0, 0);
  ClickAt(window, CenterX(field), CenterY(field));
  ASSERT_TRUE(window.IsRecording());

  ::SendMessageW(window.hwnd(), WM_KEYDOWN, VK_CONTROL, 0);
  ::SendMessageW(window.hwnd(), WM_KEYDOWN, 'B', 0);
  ::SendMessageW(window.hwnd(), WM_KEYUP, 'B', 0);
  ::SendMessageW(window.hwnd(), WM_KEYUP, VK_CONTROL, 0);

  EXPECT_FALSE(window.IsRecording());
  EXPECT_FALSE(window.HasRecordError());
  EXPECT_TRUE(window.hotkeyText() == L"Ctrl+B");
  EXPECT_TRUE(recorded == L"Ctrl+B");
  EXPECT_TRUE(window.hotkeyTip() == L"已录制并保存，立即生效");
  EXPECT_TRUE(window.layout().sections[0].tip.w > 0.f);
  // 再录制时清掉旧提示
  ClickAt(window, CenterX(field), CenterY(field));
  EXPECT_TRUE(window.IsRecording());
  EXPECT_TRUE(window.layout().sections[0].tip.w == 0.f);

  window.Hide();
}

// 上层试注册失败（占用）时不换键帽、不落库，红提示文案由上层给
TEST(settings_hotkey_recording_keeps_old_combo_when_registration_fails) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  xcap::SettingsWindow window;
  ASSERT_TRUE(window.Create(::GetModuleHandleW(nullptr), &renderer));
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  window.Show(monitor, SampleState());

  window.SetOnHotkeyRecorded([&window](const std::wstring&) {
    window.ShowHotkeyTipError(L"该组合常被 QQ 占用，未保存，沿用原组合");
    return false;
  });
  const xcap::Rect field = window.ControlRectForTest(0, 0);
  ClickAt(window, CenterX(field), CenterY(field));
  ASSERT_TRUE(window.IsRecording());
  ::SendMessageW(window.hwnd(), WM_KEYDOWN, VK_CONTROL, 0);
  ::SendMessageW(window.hwnd(), WM_KEYDOWN, 'B', 0);
  ::SendMessageW(window.hwnd(), WM_KEYUP, 'B', 0);
  ::SendMessageW(window.hwnd(), WM_KEYUP, VK_CONTROL, 0);

  EXPECT_FALSE(window.IsRecording());
  EXPECT_TRUE(window.HasRecordError());
  // 原组合保持不变
  EXPECT_TRUE(window.hotkeyText() == L"Ctrl+Shift+A");
  EXPECT_TRUE(window.hotkeyTip() == L"该组合常被 QQ 占用，未保存，沿用原组合");

  window.Hide();
}

// 系统保留组合（Ctrl+Alt+Del）当场红字拒绝，不进上层
TEST(settings_hotkey_recording_rejects_reserved_combination) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  xcap::SettingsWindow window;
  ASSERT_TRUE(window.Create(::GetModuleHandleW(nullptr), &renderer));
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  window.Show(monitor, SampleState());

  bool called = false;
  window.SetOnHotkeyRecorded([&called](const std::wstring&) {
    called = true;
    return true;
  });
  const xcap::Rect field = window.ControlRectForTest(0, 0);
  ClickAt(window, CenterX(field), CenterY(field));
  ASSERT_TRUE(window.IsRecording());
  ::SendMessageW(window.hwnd(), WM_KEYDOWN, VK_CONTROL, 0);
  ::SendMessageW(window.hwnd(), WM_KEYDOWN, VK_MENU, 0);
  ::SendMessageW(window.hwnd(), WM_KEYDOWN, VK_DELETE, 0);
  ::SendMessageW(window.hwnd(), WM_KEYUP, VK_DELETE, 0);
  ::SendMessageW(window.hwnd(), WM_KEYUP, VK_MENU, 0);
  ::SendMessageW(window.hwnd(), WM_KEYUP, VK_CONTROL, 0);

  EXPECT_FALSE(called);
  EXPECT_TRUE(window.HasRecordError());
  EXPECT_TRUE(window.hotkeyText() == L"Ctrl+Shift+A");
  EXPECT_TRUE(window.hotkeyTip() == L"这是 Windows 保留组合，无法注册");

  window.Hide();
}

// 录制中按 Esc ＝ 放弃录制但不关窗口；非录制态按 Esc 才关窗
TEST(settings_hotkey_recording_escape_cancels_only_recording) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  xcap::SettingsWindow window;
  ASSERT_TRUE(window.Create(::GetModuleHandleW(nullptr), &renderer));
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  window.Show(monitor, SampleState());

  const xcap::Rect field = window.ControlRectForTest(0, 0);
  ClickAt(window, CenterX(field), CenterY(field));
  ASSERT_TRUE(window.IsRecording());
  ::SendMessageW(window.hwnd(), WM_KEYDOWN, VK_ESCAPE, 0);
  EXPECT_FALSE(window.IsRecording());
  EXPECT_TRUE(window.IsVisible());
  EXPECT_TRUE(window.hotkeyText() == L"Ctrl+Shift+A");

  // 单击窗口别处也放弃录制（窗口保持打开）
  ClickAt(window, CenterX(field), CenterY(field));
  ASSERT_TRUE(window.IsRecording());
  const xcap::RectF rect = window.physicalRect();
  ClickAt(window, static_cast<int>(rect.x) + 40, static_cast<int>(rect.y + rect.h) - 20);
  EXPECT_FALSE(window.IsRecording());
  EXPECT_TRUE(window.IsVisible());

  window.Hide();
}
