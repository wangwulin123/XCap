// 图标渲染：24 网格路径必须真的落到像素上（实施计划 T1.5a）
// 采样对象是分层窗提交前的预乘 DIB：与 FloatBar/DecisionBar 用的是同一路绘制。
#include "TestRunner.h"
#include "ui/D2DRenderer.h"
#include "ui/Icons.h"

#include <windows.h>

#include <cstring>
#include <vector>

namespace {

struct Shot {
  int width = 0;
  int height = 0;
  std::vector<uint32_t> pixels;

  uint32_t At(int x, int y) const {
    if (x < 0 || y < 0 || x >= width || y >= height) {
      return 0;
    }
    return pixels[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
  }
};

// 非透明像素包围盒：用来判断图标是否落在 24 网格内、是否非空
struct Box {
  int x0 = 0;
  int y0 = 0;
  int x1 = -1;
  int y1 = -1;

  bool Valid() const { return x1 >= x0 && y1 >= y0; }
  int W() const { return x1 - x0 + 1; }
  int H() const { return y1 - y0 + 1; }
};

Box NonEmptyBox(const Shot& shot) {
  Box box;
  bool found = false;
  for (int y = 0; y < shot.height; ++y) {
    for (int x = 0; x < shot.width; ++x) {
      if (shot.At(x, y) == 0) {
        continue;
      }
      if (!found) {
        box = Box{x, y, x, y};
        found = true;
        continue;
      }
      if (x < box.x0) {
        box.x0 = x;
      }
      if (y < box.y0) {
        box.y0 = y;
      }
      if (x > box.x1) {
        box.x1 = x;
      }
      if (y > box.y1) {
        box.y1 = y;
      }
    }
  }
  return box;
}

// 画进 surface×surface 的 32 位预乘 DIB，回读全部像素
bool RenderIcon(xcap::IconId id, float sizePx, float originX, float originY, int surface, Shot& out) {
  xcap::D2DRenderer renderer;
  if (!renderer.Initialize()) {
    return false;
  }

  HDC screen = ::GetDC(nullptr);
  HDC dc = ::CreateCompatibleDC(screen);
  ::ReleaseDC(nullptr, screen);
  if (dc == nullptr) {
    return false;
  }

  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = surface;
  info.bmiHeader.biHeight = -surface;  // 自上而下，与分层窗一致
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;

  void* raw = nullptr;
  HBITMAP bitmap = ::CreateDIBSection(dc, &info, DIB_RGB_COLORS, &raw, nullptr, 0);
  if (bitmap == nullptr || raw == nullptr) {
    ::DeleteDC(dc);
    return false;
  }
  HGDIOBJ old = ::SelectObject(dc, bitmap);
  std::memset(raw, 0, static_cast<size_t>(surface) * static_cast<size_t>(surface) * sizeof(uint32_t));

  bool drawn = false;
  if (renderer.BeginFrame(dc, surface, surface)) {
    drawn = xcap::DrawIcon(renderer, id, originX, originY, sizePx, xcap::tok::kGlassText);
    renderer.EndFrame();
  }

  out.width = surface;
  out.height = surface;
  const uint32_t* bits = static_cast<const uint32_t*>(raw);
  out.pixels.assign(bits, bits + static_cast<size_t>(surface) * static_cast<size_t>(surface));

  ::SelectObject(dc, old);
  ::DeleteObject(bitmap);
  ::DeleteDC(dc);
  return drawn;
}

}  // namespace

TEST(icons_render_non_empty_inside_24_grid) {
  for (int i = 0; i < xcap::kIconCount; ++i) {
    const xcap::IconId id = xcap::IconIdAt(i);
    ASSERT_TRUE(id != xcap::IconId::Unknown);

    Shot shot;
    std::printf("    渲染图标 %ls\n", xcap::IconName(id));
    ASSERT_TRUE(RenderIcon(id, 24.f, 6.f, 6.f, 36, shot));
    const Box box = NonEmptyBox(shot);

    std::printf("    图标 %ls 包围盒 %d..%d x %d..%d\n", xcap::IconName(id), box.x0, box.x1, box.y0,
                box.y1);
    ASSERT_TRUE(box.Valid());
    // 描边有半线宽外扩（最宽 2.2/2 = 1.1），允许 2px 余量
    EXPECT_TRUE(box.x0 >= 6 - 2);
    EXPECT_TRUE(box.y0 >= 6 - 2);
    EXPECT_TRUE(box.x1 <= 6 + 24 + 2);
    EXPECT_TRUE(box.y1 <= 6 + 24 + 2);
    // 非空且不是退化成一两个像素：图标本身要有实际体量
    EXPECT_TRUE(box.W() >= 10);
    // 向下 chevron 在 24 网格里只有 6 高（原型引导卡箭头），是扁宽字形
    EXPECT_TRUE(box.H() >= (id == xcap::IconId::ChevronDown ? 7 : 10));
  }
}

TEST(icons_render_at_18_and_24) {
  for (int i = 0; i < xcap::kIconCount; ++i) {
    const xcap::IconId id = xcap::IconIdAt(i);

    Shot shot18;
    ASSERT_TRUE(RenderIcon(id, 18.f, 2.f, 2.f, 24, shot18));
    const Box smallBox = NonEmptyBox(shot18);
    ASSERT_TRUE(smallBox.Valid());
    EXPECT_TRUE(smallBox.x0 >= 2 - 2);
    EXPECT_TRUE(smallBox.x1 <= 2 + 18 + 2);
    EXPECT_TRUE(smallBox.y0 >= 2 - 2);
    EXPECT_TRUE(smallBox.y1 <= 2 + 18 + 2);

    Shot shot24;
    ASSERT_TRUE(RenderIcon(id, 24.f, 2.f, 2.f, 30, shot24));
    const Box largeBox = NonEmptyBox(shot24);
    ASSERT_TRUE(largeBox.Valid());
    // 同一路径等比放大：大图包围盒不会反而更小（±1px 抗锯齿误差）
    EXPECT_TRUE(largeBox.W() + 1 >= smallBox.W());
    EXPECT_TRUE(largeBox.H() + 1 >= smallBox.H());
  }
}

TEST(icon_chevron_down_for_guide_card) {
  // 引导卡底部是向下的 chevron（原型 L1107），不是确认勾
  EXPECT_TRUE(xcap::IconFromName(L"chevron-down") == xcap::IconId::ChevronDown);
  EXPECT_TRUE(xcap::IconIdAt(xcap::kIconCount - 1) == xcap::IconId::ChevronDown);
}

TEST(icon_unknown_name_does_not_draw) {  EXPECT_TRUE(xcap::IconFromName(L"没有这个图标") == xcap::IconId::Unknown);
  EXPECT_TRUE(xcap::IconIdAt(-1) == xcap::IconId::Unknown);
  EXPECT_TRUE(xcap::IconIdAt(xcap::kIconCount) == xcap::IconId::Unknown);

  Shot shot;
  ASSERT_TRUE(!RenderIcon(xcap::IconId::Unknown, 24.f, 4.f, 4.f, 32, shot) ||
              !NonEmptyBox(shot).Valid());
  EXPECT_FALSE(NonEmptyBox(shot).Valid());
}

TEST(icon_names_round_trip) {
  const wchar_t* names[] = {L"capture", L"longshot", L"save",     L"cancel", L"confirm", L"to-normal",
                            L"folder",  L"settings", L"autostart", L"exit",   L"check",   L"brand"};
  for (const wchar_t* name : names) {
    const xcap::IconId id = xcap::IconFromName(name);
    EXPECT_TRUE(id != xcap::IconId::Unknown);
    EXPECT_TRUE(std::wstring(xcap::IconName(id)) == std::wstring(name));
  }
}
