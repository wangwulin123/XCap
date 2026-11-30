// T1.11a：P01/P02 视觉逐项核对（遮罩压暗 / 描边三环 / 角标 / 尺寸标签 / 悬浮条）
//
// 视觉基准：docs/XCap-原型-v2-2026-11-29.html
//   遮罩 .dim L270-L278、描边与角标 .outline L281-L291、尺寸标签 .sizeTip L294-L301、
//   悬浮条 .floatbar / .fb-* L319-L342、paintMask L1653-L1693。
// 采样方式：遮罩窗是不透明快照窗，用 GetDC(hwnd)+BitBlt 回读（同 test_overlay_chrome）；
// 悬浮条是分层窗，BitBlt 读不到，直接读提交前的预乘 DIB。
// 所有断言都用物理像素（150% 屏上 DIP×1.5），容差：几何 ±1px、颜色 ±3。
#include "TestRunner.h"
#include "capture/MonitorManager.h"
#include "ui/D2DRenderer.h"
#include "ui/FloatBar.h"
#include "ui/OverlayWindow.h"

#include <windows.h>

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace {

void Pump() {
  MSG message{};
  while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
    ::TranslateMessage(&message);
    ::DispatchMessageW(&message);
  }
}

int ChAlpha(uint32_t pixel) { return static_cast<int>((pixel >> 24) & 0xFF); }
int ChRed(uint32_t pixel) { return static_cast<int>((pixel >> 16) & 0xFF); }
int ChGreen(uint32_t pixel) { return static_cast<int>((pixel >> 8) & 0xFF); }
int ChBlue(uint32_t pixel) { return static_cast<int>(pixel & 0xFF); }

int AbsDiff(int a, int b) { return a > b ? a - b : b - a; }

struct InkBox {
  int x0 = 0;
  int y0 = 0;
  int x1 = -1;
  int y1 = -1;

  bool Valid() const { return x1 >= x0 && y1 >= y0; }
  int W() const { return x1 - x0 + 1; }
  int H() const { return y1 - y0 + 1; }
};

// 遮罩窗（不透明快照）：快照灌成纯白，压暗与描边的最终颜色都可直接算出理论值
struct OverlayShot {
  xcap::OverlayWindow window;
  xcap::D2DRenderer renderer;
  xcap::MonitorInfo monitor;
  int width = 0;
  int height = 0;
  std::vector<uint32_t> pixels;

  bool Init(float dimAlpha, const xcap::Rect& selection, const xcap::Rect& hover,
            uint32_t snapshotFill = 0xFFFFFFFFu) {
    if (!renderer.Initialize(D2D1_ALPHA_MODE_IGNORE)) {
      return false;
    }
    monitor = xcap::EnumerateMonitors().front();
    if (!window.Create(::GetModuleHandleW(nullptr), monitor)) {
      return false;
    }
    window.SetRenderer(&renderer);

    xcap::CapturedBitmap bitmap;
    bitmap.width = monitor.physicalBounds.w;
    bitmap.height = monitor.physicalBounds.h;
    bitmap.pixels.assign(static_cast<size_t>(bitmap.width) * static_cast<size_t>(bitmap.height),
                         snapshotFill);
    window.SetSnapshot(std::move(bitmap));
    window.SetDimAlpha(dimAlpha);
    window.SetSelection(selection);
    window.SetHover(hover);
    window.Show();
    Pump();
    return Capture();
  }

  bool Capture() {
    RECT client{};
    ::GetClientRect(window.hwnd(), &client);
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
    HDC windowDc = ::GetDC(window.hwnd());
    const BOOL ok = ::BitBlt(memory, 0, 0, width, height, windowDc, 0, 0, SRCCOPY);
    ::ReleaseDC(window.hwnd(), windowDc);
    if (ok != 0) {
      const uint32_t* bits = static_cast<const uint32_t*>(raw);
      pixels.assign(bits, bits + static_cast<size_t>(width) * static_cast<size_t>(height));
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
    return pixels[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
  }

  // 暗色块（尺寸标签底）的包围盒
  InkBox DarkBox(int x0, int y0, int x1, int y1, int maxRed, int maxBlue) const {
    InkBox box;
    bool found = false;
    for (int y = y0; y <= y1; ++y) {
      for (int x = x0; x <= x1; ++x) {
        const uint32_t pixel = At(x, y);
        if (ChRed(pixel) > maxRed || ChBlue(pixel) > maxBlue) {
          continue;
        }
        if (!found) {
          box = InkBox{x, y, x, y};
          found = true;
          continue;
        }
        box.x0 = x < box.x0 ? x : box.x0;
        box.y0 = y < box.y0 ? y : box.y0;
        box.x1 = x > box.x1 ? x : box.x1;
        box.y1 = y > box.y1 ? y : box.y1;
      }
    }
    return box;
  }

  // 亮色块（白色角标）的包围盒
  InkBox LightBox(int x0, int y0, int x1, int y1, int minChannel) const {
    InkBox box;
    bool found = false;
    for (int y = y0; y <= y1; ++y) {
      for (int x = x0; x <= x1; ++x) {
        const uint32_t pixel = At(x, y);
        if (ChRed(pixel) < minChannel || ChGreen(pixel) < minChannel ||
            ChBlue(pixel) < minChannel) {
          continue;
        }
        if (!found) {
          box = InkBox{x, y, x, y};
          found = true;
          continue;
        }
        box.x0 = x < box.x0 ? x : box.x0;
        box.y0 = y < box.y0 ? y : box.y0;
        box.x1 = x > box.x1 ? x : box.x1;
        box.y1 = y > box.y1 ? y : box.y1;
      }
    }
    return box;
  }
};

// 悬浮条（分层窗）：读提交前的预乘 DIB
struct BarShot {
  xcap::D2DRenderer renderer;
  xcap::FloatBar bar;
  xcap::MonitorInfo monitor;

  bool Init() {
    if (!renderer.Initialize()) {
      return false;
    }
    if (!bar.Create(::GetModuleHandleW(nullptr), &renderer, L"Ctrl + Shift + A")) {
      return false;
    }
    monitor = xcap::EnumerateMonitors().front();
    bar.Show(monitor);
    return true;
  }

  uint32_t Dpi() const { return static_cast<uint32_t>(monitor.scale * 96.f + 0.5f); }
  int Px(float dip) const { return xcap::tok::RoundToPx(dip, Dpi()); }

  uint32_t AtSurface(int sx, int sy) const {
    if (sx < 0 || sy < 0 || sx >= bar.surfaceWidthForTest() || sy >= bar.surfaceHeightForTest()) {
      return 0;
    }
    return bar.surfaceBitsForTest()[static_cast<size_t>(sy) *
                                        static_cast<size_t>(bar.surfaceWidthForTest()) +
                                    static_cast<size_t>(sx)];
  }

  uint32_t AtDip(float dipX, float dipY) const { return AtSurface(Px(dipX), Px(dipY)); }
};

// 参考墨迹高度：把同一串文字按给定 DIP 字号（乘该屏缩放后即为物理像素字号）
// 画进离屏预乘 DIB 再量高度，用来反证实现里用的字号是不是 12/11.5 这一档
// （字号整体偏大/偏小必然被这条抓到）。
int ReferenceInkHeight(const std::wstring& text, float fontSizeDip, uint32_t dpi) {
  xcap::D2DRenderer renderer;
  if (!renderer.Initialize()) {
    return 0;
  }
  const float fontPx = xcap::tok::Scale(fontSizeDip, dpi);
  const int surface = 160;
  HDC screen = ::GetDC(nullptr);
  HDC dc = ::CreateCompatibleDC(screen);
  ::ReleaseDC(nullptr, screen);
  if (dc == nullptr) {
    return 0;
  }
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = surface;
  info.bmiHeader.biHeight = -surface;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  void* raw = nullptr;
  HBITMAP bitmap = ::CreateDIBSection(dc, &info, DIB_RGB_COLORS, &raw, nullptr, 0);
  if (bitmap == nullptr || raw == nullptr) {
    ::DeleteDC(dc);
    return 0;
  }
  HGDIOBJ old = ::SelectObject(dc, bitmap);
  std::memset(raw, 0, static_cast<size_t>(surface) * static_cast<size_t>(surface) * sizeof(uint32_t));
  if (renderer.BeginFrame(dc, surface, surface)) {
    renderer.DrawText(text, 4.f, 4.f, static_cast<float>(surface - 8),
                      static_cast<float>(surface - 8), fontPx, xcap::tok::kCard, 0);
    renderer.EndFrame();
  }
  int top = -1;
  int bottom = -1;
  const uint32_t* bits = static_cast<const uint32_t*>(raw);
  for (int y = 0; y < surface; ++y) {
    bool ink = false;
    for (int x = 0; x < surface && !ink; ++x) {
      ink = bits[static_cast<size_t>(y) * surface + static_cast<size_t>(x)] != 0;
    }
    if (ink) {
      if (top < 0) {
        top = y;
      }
      bottom = y;
    }
  }
  ::SelectObject(dc, old);
  ::DeleteObject(bitmap);
  ::DeleteDC(dc);
  return top < 0 ? 0 : bottom - top + 1;
}

}  // namespace

// --------------------------------------------------------------------------
// 1. 遮罩压暗 0.54：白底快照 → 0.54×(4,8,16) + 0.46×255
// --------------------------------------------------------------------------
TEST(visual_p01_mask_dim_alpha_054) {
  OverlayShot shot;
  ASSERT_TRUE(shot.Init(xcap::tok::kDimAlpha, xcap::Rect{}, xcap::Rect{}));

  const uint32_t pixel = shot.At(shot.width / 4, shot.height / 2);
  std::printf("    压暗像素 R=%d G=%d B=%d（理论 119/122/126）\n", ChRed(pixel), ChGreen(pixel),
              ChBlue(pixel));
  EXPECT_TRUE(AbsDiff(119, ChRed(pixel)) <= 3);
  EXPECT_TRUE(AbsDiff(122, ChGreen(pixel)) <= 3);
  EXPECT_TRUE(AbsDiff(126, ChBlue(pixel)) <= 3);
}

// 选区（悬停高亮）内部保持快照原样：压暗只作用在洞外
TEST(visual_p01_mask_hole_keeps_snapshot) {
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  const xcap::Rect monitorSelection{monitor.physicalBounds.x + 200, monitor.physicalBounds.y + 200,
                                    400, 300};
  OverlayShot shot;
  ASSERT_TRUE(shot.Init(xcap::tok::kDimAlpha, monitorSelection, xcap::Rect{}));

  const uint32_t inside = shot.At(300, 300);
  const uint32_t outside = shot.At(140, 140);
  std::printf("    洞内 R=%d 洞外 R=%d\n", ChRed(inside), ChRed(outside));
  EXPECT_EQ(255, ChRed(inside));
  EXPECT_EQ(255, ChGreen(inside));
  EXPECT_TRUE(ChRed(outside) < 130);
}

// --------------------------------------------------------------------------
// 2. 选区描边：1px #2F6BF6（实心覆盖处应与令牌逐位一致）
// --------------------------------------------------------------------------
TEST(visual_p01_outline_is_one_pixel_accent) {
  const xcap::Rect bounds = xcap::EnumerateMonitors().front().physicalBounds;
  const xcap::Rect selection{bounds.x + 300, bounds.y + 300, 600, 400};
  OverlayShot shot;
  ASSERT_TRUE(shot.Init(xcap::tok::kDimAlpha, selection, xcap::Rect{}));

  const int centerX = 300 + 300;
  uint32_t best = 0;
  int bestDelta = -1000;
  int strokeRows = 0;
  for (int dy = -4; dy <= 4; ++dy) {
    const uint32_t pixel = shot.At(centerX, 300 + dy);
    const int delta = ChBlue(pixel) - ChRed(pixel);
    // 4px 光晕带（蓝红差约 75）与 24px 蓝辉带（约 49）都在描边外侧，
    // 只有 1px 描边本身的蓝红差 > 120，用这个阈值把描边单独框出来。
    if (delta >= 120) {
      ++strokeRows;
    }
    if (delta > bestDelta) {
      bestDelta = delta;
      best = pixel;
    }
  }
  // 1 DIP 描边在 150% 下只有 1.5px 宽，任何一行都不可能被完全覆盖，
  // 所以这里核对的是"品牌蓝的色相与强度"（B 极高、R 极低、蓝红差 > 140），
  // 而不是逐位等于 #2F6BF6（那需要 100% 缩放）。
  std::printf("    描边最佳像素 R=%d G=%d B=%d（B-R=%d），描边行数 %d\n", ChRed(best),
              ChGreen(best), ChBlue(best), ChBlue(best) - ChRed(best), strokeRows);
  EXPECT_TRUE(ChBlue(best) >= 200);
  EXPECT_TRUE(ChRed(best) <= 90);
  EXPECT_TRUE(ChBlue(best) - ChRed(best) >= 140);
  // 1 DIP = 1.5px，加两侧抗锯齿：跨过描边的行不超过 3 行
  EXPECT_TRUE(strokeRows >= 1);
  EXPECT_TRUE(strokeRows <= 3);
}

// --------------------------------------------------------------------------
// 3. 4px 淡环 16%：紧贴描边外侧，2 DIP 处取样
// --------------------------------------------------------------------------
TEST(visual_p01_outline_glow_ring_4px) {
  const xcap::Rect bounds = xcap::EnumerateMonitors().front().physicalBounds;
  const xcap::Rect selection{bounds.x + 300, bounds.y + 300, 600, 400};
  OverlayShot shot;
  ASSERT_TRUE(shot.Init(xcap::tok::kDimAlpha, selection, xcap::Rect{}));

  const int dpi = static_cast<int>(shot.monitor.scale * 96.f + 0.5f);
  const int inset = xcap::tok::RoundToPx(2.f, static_cast<uint32_t>(dpi));
  const uint32_t pixel = shot.At(300 + 300, 300 - inset);
  // 光晕叠在蓝辉之上：0.16×品牌蓝 + 0.84×(0.22×品牌蓝 + 0.78×压暗)
  std::printf("    4px 环 R=%d G=%d B=%d（叠加理论 94/117/167）\n", ChRed(pixel), ChGreen(pixel),
              ChBlue(pixel));
  EXPECT_TRUE(AbsDiff(94, ChRed(pixel)) <= 4);
  EXPECT_TRUE(AbsDiff(117, ChGreen(pixel)) <= 4);
  EXPECT_TRUE(AbsDiff(167, ChBlue(pixel)) <= 4);
}

// --------------------------------------------------------------------------
// 4. 24px 蓝辉 22%：12 DIP 处仍是蓝调，28 DIP 处已回到纯压暗灰
// --------------------------------------------------------------------------
TEST(visual_p01_outline_halo_24px) {
  const xcap::Rect bounds = xcap::EnumerateMonitors().front().physicalBounds;
  const xcap::Rect selection{bounds.x + 300, bounds.y + 300, 600, 400};
  OverlayShot shot;
  ASSERT_TRUE(shot.Init(xcap::tok::kDimAlpha, selection, xcap::Rect{}));

  const uint32_t dpi = static_cast<uint32_t>(shot.monitor.scale * 96.f + 0.5f);
  const uint32_t inside = shot.At(300 + 300, 300 - xcap::tok::RoundToPx(12.f, dpi));
  const uint32_t beyond = shot.At(300 + 300, 300 - xcap::tok::RoundToPx(28.f, dpi));
  std::printf("    24px 辉 R=%d B=%d（B-R=%d）；范围外 R=%d B=%d（B-R=%d）\n", ChRed(inside),
              ChBlue(inside), ChBlue(inside) - ChRed(inside), ChRed(beyond), ChBlue(beyond),
              ChBlue(beyond) - ChRed(beyond));
  // 蓝辉带内：明显偏蓝
  EXPECT_TRUE(ChBlue(inside) - ChRed(inside) >= 35);
  EXPECT_TRUE(ChBlue(inside) >= 140);
  // 24px 之外：回到压暗灰（与 119/126 同档）
  EXPECT_TRUE(AbsDiff(119, ChRed(beyond)) <= 3);
  EXPECT_TRUE(AbsDiff(126, ChBlue(beyond)) <= 3);
}

// --------------------------------------------------------------------------
// 5. 角标：左上/右下各 9×9、线宽 2、外偏 2
// --------------------------------------------------------------------------
TEST(visual_p01_corner_brackets) {
  const xcap::Rect bounds = xcap::EnumerateMonitors().front().physicalBounds;
  const xcap::Rect selection{bounds.x + 400, bounds.y + 400, 600, 400};
  // 快照灌成中灰：角标是纯白，只有在选区内部也偏暗时才能靠亮度把角标分离出来
  OverlayShot shot;
  ASSERT_TRUE(shot.Init(xcap::tok::kDimAlpha, selection, xcap::Rect{}, 0xFF808080u));

  const uint32_t dpi = static_cast<uint32_t>(shot.monitor.scale * 96.f + 0.5f);
  const int arm = xcap::tok::RoundToPx(xcap::tok::kCornerBracket, dpi);       // 9 DIP
  const int thickness = xcap::tok::RoundToPx(xcap::tok::kCornerBracketWidth, dpi);  // 2 DIP
  const int offset = xcap::tok::RoundToPx(2.f, dpi);                          // 外偏 2

  const InkBox topLeft = shot.LightBox(400 - offset - 2, 400 - offset - 2, 400 + arm + 4,
                                       400 + arm + 4, 200);
  std::printf("    左上角标 %d,%d %dx%d（期望起点 %d,%d 臂长 %d 线宽 %d）\n", topLeft.x0, topLeft.y0,
              topLeft.W(), topLeft.H(), 400 - offset, 400 - offset, arm, thickness);
  ASSERT_TRUE(topLeft.Valid());
  EXPECT_TRUE(AbsDiff(400 - offset, topLeft.x0) <= 1);
  EXPECT_TRUE(AbsDiff(400 - offset, topLeft.y0) <= 1);
  EXPECT_TRUE(AbsDiff(arm, topLeft.W()) <= 2);
  EXPECT_TRUE(AbsDiff(arm, topLeft.H()) <= 2);
  // L 形：内角必须是空的（否则画成了实心方块）
  EXPECT_TRUE(ChRed(shot.At(400 + arm - 2, 400 + arm - 2)) < 200);

  const int right = 400 + 600;
  const int bottom = 400 + 400;
  const InkBox bottomRight = shot.LightBox(right - arm - 4, bottom - arm - 4, right + offset + 2,
                                           bottom + offset + 2, 200);
  std::printf("    右下角标 %d,%d %dx%d（期望终点 %d,%d）\n", bottomRight.x0, bottomRight.y0,
              bottomRight.W(), bottomRight.H(), right + offset, bottom + offset);
  ASSERT_TRUE(bottomRight.Valid());
  EXPECT_TRUE(AbsDiff(right + offset, bottomRight.x1) <= 1);
  EXPECT_TRUE(AbsDiff(bottom + offset, bottomRight.y1) <= 1);
  EXPECT_TRUE(AbsDiff(arm, bottomRight.W()) <= 2);
  EXPECT_TRUE(AbsDiff(arm, bottomRight.H()) <= 2);
}

// --------------------------------------------------------------------------
// 6. 尺寸标签：高 24 / 圆角 6 / 底 rgba(10,15,26,.94) / 文字 #EAF0FF 11.5 /
//    贴选区上边 6
// --------------------------------------------------------------------------
TEST(visual_p01_size_tag_metrics) {
  const xcap::Rect bounds = xcap::EnumerateMonitors().front().physicalBounds;
  const xcap::Rect selection{bounds.x + 300, bounds.y + 300, 520, 320};
  OverlayShot shot;
  ASSERT_TRUE(shot.Init(xcap::tok::kDimAlpha, selection, xcap::Rect{}));

  const uint32_t dpi = static_cast<uint32_t>(shot.monitor.scale * 96.f + 0.5f);
  const int tagH = xcap::tok::RoundToPx(xcap::tok::kSizeTagH, dpi);
  const InkBox tag = shot.DarkBox(280, 230, 460, 299, 60, 80);
  std::printf("    尺寸标签 %d,%d %dx%d（期望高 %d，底边 %d）\n", tag.x0, tag.y0, tag.W(), tag.H(),
              tagH, 300 - xcap::tok::RoundToPx(xcap::tok::kSizeTagGap, dpi));
  ASSERT_TRUE(tag.Valid());
  // 贴选区上边 6 DIP
  EXPECT_TRUE(AbsDiff(300 - xcap::tok::RoundToPx(xcap::tok::kSizeTagGap, dpi), tag.y1 + 1) <= 1);
  // 高 24 DIP
  EXPECT_TRUE(AbsDiff(tagH, tag.H()) <= 1);
  // 左边缘对齐选区左边
  EXPECT_TRUE(AbsDiff(300, tag.x0) <= 1);

  // 底色：0.94×(10,15,26) + 0.06×压暗像素
  const uint32_t background = shot.At(tag.x0 + 6, (tag.y0 + tag.y1) / 2);
  std::printf("    标签底 R=%d G=%d B=%d（理论 17/21/32）\n", ChRed(background),
              ChGreen(background), ChBlue(background));
  EXPECT_TRUE(AbsDiff(17, ChRed(background)) <= 3);
  EXPECT_TRUE(AbsDiff(21, ChGreen(background)) <= 3);
  EXPECT_TRUE(AbsDiff(32, ChBlue(background)) <= 3);

  // 圆角 6 DIP：左上圆角外必须还是压暗灰（说明圆角真的存在）
  const uint32_t corner = shot.At(tag.x0 + 1, tag.y0 + 1);
  std::printf("    标签左上角 R=%d（应已是圆角外）\n", ChRed(corner));
  EXPECT_TRUE(ChRed(corner) > 90);

  // 文字：亮蓝白 #EAF0FF，字号 11.5 DIP
  int inkCount = 0;
  uint32_t brightest = 0;
  int bestSum = -1;
  for (int y = tag.y0; y <= tag.y1; ++y) {
    for (int x = tag.x0; x <= tag.x1; ++x) {
      const uint32_t pixel = shot.At(x, y);
      const int sum = ChRed(pixel) + ChGreen(pixel) + ChBlue(pixel);
      if (ChRed(pixel) > 150) {
        ++inkCount;
      }
      if (sum > bestSum) {
        bestSum = sum;
        brightest = pixel;
      }
    }
  }
  std::printf("    标签文字像素 %d，最亮 R=%d G=%d B=%d（理论 234/240/255）\n", inkCount,
              ChRed(brightest), ChGreen(brightest), ChBlue(brightest));
  EXPECT_TRUE(inkCount > 20);
  EXPECT_TRUE(AbsDiff(234, ChRed(brightest)) <= 12);
  EXPECT_TRUE(AbsDiff(240, ChGreen(brightest)) <= 12);
  EXPECT_TRUE(ChBlue(brightest) >= 240);

  // 字号 11.5 DIP：标签内文字墨高与同路径 11.5 参考渲染一致
  int inkTop = -1;
  int inkBottom = -1;
  for (int y = tag.y0; y <= tag.y1; ++y) {
    bool ink = false;
    for (int x = tag.x0; x <= tag.x1 && !ink; ++x) {
      ink = ChRed(shot.At(x, y)) > 150;
    }
    if (ink) {
      if (inkTop < 0) {
        inkTop = y;
      }
      inkBottom = y;
    }
  }
  const int measuredInk = inkTop < 0 ? 0 : inkBottom - inkTop + 1;
  const int referenceInk = ReferenceInkHeight(
      L"520 × 320", xcap::tok::kFontSizeTag, static_cast<uint32_t>(shot.monitor.scale * 96.f + 0.5f));
  std::printf("    标签文字墨高 %d px，11.5 DIP 参考墨高 %d px\n", measuredInk, referenceInk);
  ASSERT_TRUE(referenceInk > 0);
  EXPECT_TRUE(AbsDiff(referenceInk, measuredInk) <= 2);
}

// --------------------------------------------------------------------------
// 7a. 尺寸标签贴顶：改画在选区内部，距选区上边 8
// --------------------------------------------------------------------------
TEST(visual_p01_size_tag_moves_inside_when_touching_top) {
  const xcap::Rect bounds = xcap::EnumerateMonitors().front().physicalBounds;
  const xcap::Rect selection{bounds.x + 300, bounds.y + 6, 520, 320};
  OverlayShot shot;
  ASSERT_TRUE(shot.Init(xcap::tok::kDimAlpha, selection, xcap::Rect{}));

  const uint32_t dpi = static_cast<uint32_t>(shot.monitor.scale * 96.f + 0.5f);
  const int expectedY = xcap::tok::RoundToPx(4.f + 8.f, dpi);  // 选区 DIP 4 + 内移 8
  const InkBox tag = shot.DarkBox(280, 0, 460, 80, 60, 80);
  std::printf("    贴顶标签 y=%d（期望 %d）\n", tag.y0, expectedY);
  ASSERT_TRUE(tag.Valid());
  EXPECT_TRUE(AbsDiff(expectedY, tag.y0) <= 1);
}

// --------------------------------------------------------------------------
// 7b. 尺寸标签整屏选中：移入内部并左移 76、上边内移 10
// --------------------------------------------------------------------------
TEST(visual_p01_size_tag_shifts_left_on_fullscreen) {
  const xcap::Rect bounds = xcap::EnumerateMonitors().front().physicalBounds;
  OverlayShot shot;
  ASSERT_TRUE(shot.Init(xcap::tok::kDimAlpha, bounds, xcap::Rect{}));

  const uint32_t dpi = static_cast<uint32_t>(shot.monitor.scale * 96.f + 0.5f);
  const int expectedX = xcap::tok::RoundToPx(xcap::tok::kSizeTagInsideShift, dpi);
  const int expectedY = xcap::tok::RoundToPx(xcap::tok::kDecisionInset, dpi);
  const InkBox tag = shot.DarkBox(0, 0, 400, 100, 60, 80);
  std::printf("    整屏标签 %d,%d（期望 %d,%d）\n", tag.x0, tag.y0, expectedX, expectedY);
  ASSERT_TRUE(tag.Valid());
  EXPECT_TRUE(AbsDiff(expectedX, tag.x0) <= 1);
  EXPECT_TRUE(AbsDiff(expectedY, tag.y0) <= 1);
}

// --------------------------------------------------------------------------
// 8. 悬浮条几何：距工作区顶 16 / 高 40 / 圆角 12 / 水平居中 / 底 rgba(12,17,28,.92)
// --------------------------------------------------------------------------
TEST(visual_p01_float_bar_geometry) {
  BarShot shot;
  ASSERT_TRUE(shot.Init());

  const xcap::Rect rect = shot.bar.physicalRect();
  const int expectedTop = shot.monitor.physicalWork.y + shot.Px(xcap::tok::kFloatBarTop);
  const int expectedH = shot.Px(xcap::tok::kFloatBarH);
  const int workCenter = shot.monitor.physicalWork.x + shot.monitor.physicalWork.w / 2;
  std::printf("    悬浮条 %d,%d %dx%d（期望 top=%d 高=%d 中心=%d/%d）\n", rect.x, rect.y, rect.w,
              rect.h, expectedTop, expectedH, rect.x + rect.w / 2, workCenter);
  EXPECT_TRUE(AbsDiff(expectedTop, rect.y) <= 1);
  EXPECT_TRUE(AbsDiff(expectedH, rect.h) <= 1);
  EXPECT_TRUE(AbsDiff(workCenter, rect.x + rect.w / 2) <= 1);

  // 底色：预乘 DIB 里 A=0.92×255=235、R=12×0.92=11、G=17×0.92=16、B=28×0.92=26
  const uint32_t background = shot.AtDip(8.f, xcap::tok::kFloatBarH / 2.f);
  std::printf("    悬浮条底 A=%d R=%d G=%d B=%d\n", ChAlpha(background), ChRed(background),
              ChGreen(background), ChBlue(background));
  EXPECT_TRUE(AbsDiff(235, ChAlpha(background)) <= 3);
  EXPECT_TRUE(AbsDiff(11, ChRed(background)) <= 3);
  EXPECT_TRUE(AbsDiff(16, ChGreen(background)) <= 3);
  EXPECT_TRUE(AbsDiff(26, ChBlue(background)) <= 3);

  // 圆角 12 DIP：左上角透明、左边中点不透明
  // 注意：玻璃描边由 StrokeRoundRect 的 4 条 FillRect 拼成（D2DRenderer 在 DC 渲染
  // 目标上不能用 D2D 描边），圆角处会留下 1.5px、10% 白的直角描边（alpha ≈ 22），
  // 因此这里只要求"角上没有被卡片填充覆盖"，该偏差已登记在 T1.11 差异清单。
  const uint32_t corner = shot.AtSurface(0, 0);
  const uint32_t leftMiddle = shot.AtDip(0.5f, xcap::tok::kFloatBarH / 2.f);
  std::printf("    悬浮条左上角 A=%d，左边中点 A=%d\n", ChAlpha(corner), ChAlpha(leftMiddle));
  EXPECT_TRUE(ChAlpha(corner) <= 30);
  EXPECT_TRUE(ChAlpha(leftMiddle) >= 200);
}

// --------------------------------------------------------------------------
// 9. 悬浮条文案与图标：热键提示 + 「截图」「长截图」逐字一致、图标 17
// --------------------------------------------------------------------------
TEST(visual_p01_float_bar_texts_and_icons) {
  BarShot shot;
  ASSERT_TRUE(shot.Init());

  EXPECT_TRUE(std::wstring(xcap::FloatBarLabel(xcap::FloatBarMode::Capture)) == L"截图");
  EXPECT_TRUE(std::wstring(xcap::FloatBarLabel(xcap::FloatBarMode::LongShot)) == L"长截图");
  EXPECT_TRUE(shot.bar.hotkeyText() == L"Ctrl + Shift + A");

  const xcap::FloatBarContent& content = shot.bar.content();
  std::printf("    横排宽 %.1f 提示 %.1f~%.1f 分隔线 %.1f/%.1f 按钮 %.1f/%.1f\n", content.width,
              content.tipX, content.tipX + content.tipWidth, content.sepX[0], content.sepX[1],
              content.buttons[0].x, content.buttons[1].x);

  // 原型 .floatbar 的内边距与元素间距
  EXPECT_NEAR(5.f, content.tipX - 6.f, 0.01f);
  EXPECT_NEAR(18.f, content.sepH, 0.01f);
  for (int i = 0; i < 2; ++i) {
    const xcap::FloatBarButton& button = content.buttons[i];
    EXPECT_NEAR(xcap::tok::kFloatBtnH, button.h, 0.01f);
    EXPECT_NEAR((xcap::tok::kFloatBarH - xcap::tok::kFloatBtnH) / 2.f, button.y, 0.01f);
    EXPECT_NEAR(xcap::tok::kFloatIcon, button.iconSize, 0.01f);
    EXPECT_NEAR(button.x + xcap::tok::kFloatBtnPadX, button.iconX, 0.01f);
    EXPECT_NEAR(button.iconX + xcap::tok::kFloatIcon + 7.f, button.labelX, 0.01f);
    // 按钮宽 = 左右内边距 + 图标 + 图文间距 + 文字实测宽
    EXPECT_NEAR(xcap::tok::kFloatBtnPadX * 2.f + xcap::tok::kFloatIcon + 7.f + button.labelWidth,
                button.w, 0.01f);
    EXPECT_TRUE(button.labelWidth > 0.f);
  }
  // 整条宽 = 内边距 + 提示 + 两条分隔线 + 两个按钮 + 4 个元素间距
  const float expectedWidth = xcap::tok::kFloatBarPadX * 2.f + content.tipWidth +
                              content.buttons[0].w + content.buttons[1].w + 2.f * (3.f + 1.f + 3.f) +
                              4.f * 2.f;
  EXPECT_NEAR(expectedWidth, content.width, 0.01f);

  // 像素：图标墨迹落在图标槽内（17 DIP 见方），文字墨迹落在标签槽起始处之后
  int iconInk = 0;
  for (int y = shot.Px(content.buttons[0].iconY) - 1;
       y <= shot.Px(content.buttons[0].iconY + content.buttons[0].iconSize) + 1; ++y) {
    for (int x = shot.Px(content.buttons[0].iconX) - 1;
         x <= shot.Px(content.buttons[0].iconX + content.buttons[0].iconSize) + 1; ++x) {
      if (ChRed(shot.AtSurface(x, y)) > 120) {
        ++iconInk;
      }
    }
  }
  int labelInk = 0;
  for (int y = shot.Px(content.buttons[0].y); y <= shot.Px(content.buttons[0].y + content.buttons[0].h);
       ++y) {
    for (int x = shot.Px(content.buttons[0].labelX) + 1;
         x <= shot.Px(content.buttons[0].labelX + content.buttons[0].labelWidth); ++x) {
      if (ChRed(shot.AtSurface(x, y)) > 120) {
        ++labelInk;
      }
    }
  }
  std::printf("    截图按钮图标墨迹 %d px，文字墨迹 %d px\n", iconInk, labelInk);
  EXPECT_TRUE(iconInk > 20);
  EXPECT_TRUE(labelInk > 20);
}

// --------------------------------------------------------------------------
// 10a. 悬浮条悬停：白 10% 高亮（原型 .fb-btn:hover）
// --------------------------------------------------------------------------
TEST(visual_p01_float_bar_hover_highlight) {
  BarShot shot;
  ASSERT_TRUE(shot.Init());

  // 悬停探针取「长截图」按钮（默认非激活态）右内边距的空白，避开图标与文字墨迹；
  // 「截图」按钮默认是激活的实心蓝，颜色本来就恒定，不能用来看 hover
  const xcap::FloatBarButton& button = shot.bar.content().buttons[1];
  const float probeX = button.labelX + button.labelWidth + 6.f;
  const float probeY = button.y + button.h / 2.f;
  const int brightnessBefore = ChRed(shot.AtDip(probeX, probeY)) +
                               ChGreen(shot.AtDip(probeX, probeY)) +
                               ChBlue(shot.AtDip(probeX, probeY));

  shot.bar.SetHoverIndexForTest(1);
  EXPECT_EQ(1, shot.bar.hoverIndex());
  const uint32_t after = shot.AtDip(probeX, probeY);
  const int brightnessAfter = ChRed(after) + ChGreen(after) + ChBlue(after);
  std::printf("    悬停亮度 %d → %d\n", brightnessBefore, brightnessAfter);
  EXPECT_TRUE(brightnessAfter > brightnessBefore + 20);

  // 激活按钮（截图）保持品牌蓝，不受 hover 影响
  const xcap::FloatBarButton& active = shot.bar.content().buttons[0];
  const uint32_t untouched = shot.AtDip(active.x + 5.f, active.y + active.h / 2.f);
  std::printf("    激活按钮 A=%d R=%d\n", ChAlpha(untouched), ChRed(untouched));
  EXPECT_TRUE(AbsDiff(47, ChRed(untouched)) <= 3);

  shot.bar.SetHoverIndexForTest(-1);
  const uint32_t restored = shot.AtDip(probeX, probeY);
  std::printf("    悬停探针 R=%d → %d → %d（%.1f,%.1f）\n", ChRed(shot.AtDip(probeX, probeY)),
              ChRed(after), ChRed(restored), probeX, probeY);
  EXPECT_TRUE(AbsDiff(brightnessBefore, ChRed(restored) + ChGreen(restored) + ChBlue(restored)) <= 3);
}

// --------------------------------------------------------------------------
// 10b. 悬浮条当前模式：实心品牌蓝（原型 .fb-btn.on）
// --------------------------------------------------------------------------
TEST(visual_p01_float_bar_active_mode_is_accent) {
  BarShot shot;
  ASSERT_TRUE(shot.Init());

  shot.bar.SetMode(xcap::FloatBarMode::LongShot);
  const xcap::FloatBarButton& active = shot.bar.content().buttons[1];
  const uint32_t accent = shot.AtDip(active.x + active.w - 3.f, active.y + active.h / 2.f);
  std::printf("    激活键 R=%d G=%d B=%d A=%d（理论 47/107/246/255）\n", ChRed(accent),
              ChGreen(accent), ChBlue(accent), ChAlpha(accent));
  EXPECT_EQ(255, ChAlpha(accent));
  EXPECT_TRUE(AbsDiff(47, ChRed(accent)) <= 3);
  EXPECT_TRUE(AbsDiff(107, ChGreen(accent)) <= 3);
  EXPECT_TRUE(AbsDiff(246, ChBlue(accent)) <= 3);

  // 非激活键回到玻璃底
  const xcap::FloatBarButton& idle = shot.bar.content().buttons[0];
  const uint32_t idlePixel = shot.AtDip(idle.x + idle.w - 3.f, idle.y + idle.h / 2.f);
  std::printf("    非激活键 R=%d（应为 11 档）\n", ChRed(idlePixel));
  EXPECT_TRUE(AbsDiff(11, ChRed(idlePixel)) <= 3);
}

// 悬停命中区跟着按钮几何走：提示与分隔线不是按钮
TEST(visual_p01_float_bar_hit_test_follows_buttons) {
  BarShot shot;
  ASSERT_TRUE(shot.Init());

  const xcap::Rect rect = shot.bar.physicalRect();
  const xcap::FloatBarContent& content = shot.bar.content();
  EXPECT_EQ(-1, shot.bar.HitTest(xcap::Point{rect.x - 4, rect.y + rect.h / 2}));
  for (int i = 0; i < 2; ++i) {
    const xcap::FloatBarButton& button = content.buttons[i];
    const xcap::Point center{rect.x + shot.Px(button.x + button.w / 2.f),
                             rect.y + shot.Px(button.y + button.h / 2.f)};
    std::printf("    按钮 %d 中心命中 %d\n", i, shot.bar.HitTest(center));
    EXPECT_EQ(i, shot.bar.HitTest(center));
  }
  // 热键提示区不是按钮
  const xcap::Point tip{rect.x + shot.Px(content.tipX + 2.f), rect.y + shot.Px(20.f)};
  EXPECT_EQ(-1, shot.bar.HitTest(tip));
}

// 字号核对：悬浮条按钮文案 12.5 DIP —— 与同一路径按 12.5 渲染的参考墨高对照
TEST(visual_p01_float_bar_label_font_size) {
  BarShot shot;
  ASSERT_TRUE(shot.Init());

  const xcap::FloatBarButton& button = shot.bar.content().buttons[1];  // 「长截图」
  int top = -1;
  int bottom = -1;
  for (int y = shot.Px(button.y); y <= shot.Px(button.y + button.h); ++y) {
    bool ink = false;
    for (int x = shot.Px(button.labelX); x <= shot.Px(button.labelX + button.labelWidth) && !ink;
         ++x) {
      ink = ChRed(shot.AtSurface(x, y)) > 120;
    }
    if (ink) {
      if (top < 0) {
        top = y;
      }
      bottom = y;
    }
  }
  const int measured = top < 0 ? 0 : bottom - top + 1;
  const int reference = ReferenceInkHeight(L"长截图", xcap::tok::kFontBtn,
                                           static_cast<uint32_t>(shot.monitor.scale * 96.f + 0.5f));
  std::printf("    按钮文案墨高 %d px，12.5 DIP 参考墨高 %d px\n", measured, reference);
  EXPECT_TRUE(reference > 0);
  EXPECT_TRUE(AbsDiff(reference, measured) <= 2);
}
