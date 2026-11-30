// 决策动作的数据链路：遮罩快照合成选区 + 键盘转发（T1.5d）
#include "TestRunner.h"
#include "ui/OverlayHost.h"

#include <windows.h>

namespace {

void PumpOnce() {
  MSG message{};
  while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
    ::TranslateMessage(&message);
    ::DispatchMessageW(&message);
  }
}

}  // namespace

TEST(compose_selection_uses_frozen_snapshot) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.Show());

  const xcap::Rect monitor = host.monitors().front().physicalBounds;
  const xcap::Rect selection{monitor.x + 120, monitor.y + 90, 400, 300};
  host.SetSelection(selection);

  const xcap::Result<xcap::CapturedBitmap> composed = host.ComposeSelection();
  ASSERT_TRUE(composed.IsOk());
  EXPECT_EQ(400, composed.value().width);
  EXPECT_EQ(300, composed.value().height);
  EXPECT_EQ(static_cast<size_t>(400 * 300), composed.value().pixels.size());

  // 合成结果必须来自冻结快照而不是再去抓一次屏（此时屏幕上盖着遮罩）
  const xcap::CapturedBitmap& snapshot = host.windowAt(0)->snapshot();
  ASSERT_TRUE(snapshot.IsValid());
  const int localX = 40;
  const int localY = 30;
  const uint32_t expected =
      snapshot.At(selection.x - monitor.x + localX, selection.y - monitor.y + localY);
  EXPECT_EQ(expected, composed.value().At(localX, localY));

  host.Hide();
  host.Destroy();
}

TEST(compose_selection_rejects_empty_selection) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.Show());
  host.SetSelection(xcap::Rect{});
  EXPECT_TRUE(host.ComposeSelection().IsErr());
  host.Hide();
  host.Destroy();
}

TEST(overlay_forwards_enter_key_to_host) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);

  UINT receivedKey = 0;
  int calls = 0;
  host.SetOnKey([&receivedKey, &calls](UINT virtualKey, bool) {
    receivedKey = virtualKey;
    ++calls;
  });
  ASSERT_TRUE(host.Show());

  const HWND window = host.windowAt(0)->hwnd();
  ::PostMessageW(window, WM_KEYDOWN, VK_RETURN, 0);
  PumpOnce();
  EXPECT_EQ(1, calls);
  EXPECT_EQ(static_cast<UINT>(VK_RETURN), receivedKey);

  // Esc 仍走遮罩自己的退出路径，不重复转发给会话层
  ::PostMessageW(window, WM_KEYDOWN, VK_ESCAPE, 0);
  PumpOnce();
  EXPECT_EQ(1, calls);
  EXPECT_FALSE(host.IsVisible());

  host.Destroy();
}
