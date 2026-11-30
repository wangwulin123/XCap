// 遮罩上的框选视觉：描边与尺寸标签确实落到窗口像素上（T1.3c）
#include "TestRunner.h"
#include "ui/OverlayHost.h"

#include <windows.h>

#include <vector>

namespace {

void PumpOnce() {
  MSG message{};
  while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
    ::TranslateMessage(&message);
    ::DispatchMessageW(&message);
  }
}

struct WindowPixels {
  int width = 0;
  int height = 0;
  std::vector<uint32_t> pixels;

  bool Capture(HWND window) {
    RECT client{};
    ::GetClientRect(window, &client);
    width = client.right - client.left;
    height = client.bottom - client.top;
    if (width <= 0 || height <= 0) {
      return false;
    }
    HDC screen = ::GetDC(nullptr);
    HDC memory = ::CreateCompatibleDC(screen);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* raw = nullptr;
    HBITMAP bitmap = ::CreateDIBSection(memory, &info, DIB_RGB_COLORS, &raw, nullptr, 0);
    HGDIOBJ old = ::SelectObject(memory, bitmap);
    HDC windowDc = ::GetDC(window);
    const BOOL ok = ::BitBlt(memory, 0, 0, width, height, windowDc, 0, 0, SRCCOPY);
    ::ReleaseDC(window, windowDc);
    if (ok) {
      const uint32_t* bits = static_cast<const uint32_t*>(raw);
      pixels.assign(bits, bits + static_cast<size_t>(width) * height);
    }
    ::SelectObject(memory, old);
    ::DeleteObject(bitmap);
    ::DeleteDC(memory);
    ::ReleaseDC(nullptr, screen);
    return ok != 0;
  }

  uint32_t At(int x, int y) const {
    if (x < 0 || y < 0 || x >= width || y >= height) {
      return 0;
    }
    return pixels[static_cast<size_t>(y) * width + x];
  }
};

int Red(uint32_t pixel) { return static_cast<int>((pixel >> 16) & 0xFF); }
int Blue(uint32_t pixel) { return static_cast<int>(pixel & 0xFF); }

}  // namespace

TEST(overlay_chrome_draws_border_and_size_tag) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.Show());
  PumpOnce();

  const xcap::Rect monitor = host.monitors().front().physicalBounds;
  const xcap::Rect selection{monitor.x + 200, monitor.y + 200, 400, 300};
  host.SetSelection(selection);
  PumpOnce();

  WindowPixels shot;
  ASSERT_TRUE(shot.Capture(host.windowAt(0)->hwnd()));

  // 描边：选区上边中点附近应出现品牌蓝（#2F6BF6，B 远大于 R）
  int best = -1000;
  int bestBlue = 0;
  for (int dy = -3; dy <= 3; ++dy) {
    const uint32_t pixel = shot.At(200 + 200, 200 + dy);
    if (Blue(pixel) - Red(pixel) > best) {
      best = Blue(pixel) - Red(pixel);
      bestBlue = Blue(pixel);
    }
  }
  std::printf("    描边 B=%d (B-R=%d)\n", bestBlue, best);
  EXPECT_TRUE(bestBlue > 150);
  EXPECT_TRUE(best > 60);

  // 尺寸标签：选区上方 6..30 内出现深色标签底
  int dark = 0;
  for (int dy = 6; dy <= 30; ++dy) {
    for (int dx = 0; dx < 60; ++dx) {
      const uint32_t pixel = shot.At(200 + dx, 200 - dy);
      if (Red(pixel) < 40 && Blue(pixel) < 60) {
        ++dark;
      }
    }
  }
  std::printf("    标签底色像素 %d\n", dark);
  EXPECT_TRUE(dark > 100);

  host.Hide();
  host.Destroy();
}

// 连续多次更新选区（拖拽中每帧都会重绘）：描边必须始终跟着最新选区
TEST(overlay_chrome_follows_repeated_selection_updates) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.Show());
  PumpOnce();

  const xcap::Rect monitor = host.monitors().front().physicalBounds;
  const HWND window = host.windowAt(0)->hwnd();

  for (int step = 0; step < 4; ++step) {
    const int x = monitor.x + 120 + step * 40;
    const int y = monitor.y + 160 + step * 30;
    host.SetSelection(xcap::Rect{x, y, 300, 200});
    PumpOnce();

    WindowPixels shot;
    ASSERT_TRUE(shot.Capture(window));

    // 上边中点：品牌蓝（B 远大于 R）
    int best = -1000;
    for (int dy = -3; dy <= 3; ++dy) {
      const uint32_t pixel = shot.At(120 + step * 40 + 150, 160 + step * 30 + dy);
      if (Blue(pixel) - Red(pixel) > best) {
        best = Blue(pixel) - Red(pixel);
      }
    }
    std::printf("    第 %d 次描边 B-R=%d\n", step, best);
    EXPECT_TRUE(best > 60);
  }

  host.Hide();
  host.Destroy();
}
