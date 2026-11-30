#include "TestRunner.h"
#include "WindowCandidates.h"

#include <vector>

using xcap::PickWindowCandidate;
using xcap::Point;
using xcap::Rect;
using xcap::WindowCandidate;

namespace {

// 一块 200×200 的普通窗口，默认"全部可见、非最小化、非隐身、非工具窗、非自身"
WindowCandidate MakeWindow(int x, int y, int w, int h, int zOrder) {
  WindowCandidate window;
  window.rect = Rect{x, y, w, h};
  window.zOrder = zOrder;
  return window;
}

// 覆盖整个"屏幕"的桌面窗口
WindowCandidate MakeDesktopWindow(const Rect& screen, int zOrder) {
  return MakeWindow(screen.x, screen.y, screen.w, screen.h, zOrder);
}

}  // namespace

// 没有任何窗口候选时不可能命中
TEST(window_candidates_empty_list_returns_minus_one) {
  EXPECT_EQ(-1, PickWindowCandidate({}, Point{10, 10}));
}

// 点在矩形外不命中；边界遵循左闭右开（右下边不算命中，避免相邻窗口重复）
TEST(window_candidates_point_outside_rect_misses) {
  const std::vector<WindowCandidate> windows = {MakeWindow(100, 100, 200, 200, 1)};
  EXPECT_EQ(-1, PickWindowCandidate(windows, Point{99, 150}));
  EXPECT_EQ(-1, PickWindowCandidate(windows, Point{150, 99}));
  EXPECT_EQ(-1, PickWindowCandidate(windows, Point{300, 150}));
  EXPECT_EQ(-1, PickWindowCandidate(windows, Point{150, 300}));
  EXPECT_EQ(0, PickWindowCandidate(windows, Point{100, 100}));
  EXPECT_EQ(0, PickWindowCandidate(windows, Point{299, 299}));
}

// 不可见 / 最小化 / DWM 隐身（cloaked）的窗口都不参与命中
TEST(window_candidates_excludes_invisible_minimized_and_cloaked) {
  WindowCandidate invisible = MakeWindow(100, 100, 200, 200, 3);
  invisible.visible = false;
  WindowCandidate minimized = MakeWindow(100, 100, 200, 200, 2);
  minimized.minimized = true;
  WindowCandidate cloaked = MakeWindow(100, 100, 200, 200, 1);
  cloaked.cloaked = true;

  const Point inside{150, 150};
  EXPECT_EQ(-1, PickWindowCandidate({invisible}, inside));
  EXPECT_EQ(-1, PickWindowCandidate({minimized}, inside));
  EXPECT_EQ(-1, PickWindowCandidate({cloaked}, inside));
  // 三者叠在一起也不命中，且不会互相"顶替"
  EXPECT_EQ(-1, PickWindowCandidate({invisible, minimized, cloaked}, inside));
}

// 本程序自有窗口（遮罩/悬浮条/设置窗）不参与命中
TEST(window_candidates_excludes_own_windows) {
  WindowCandidate own = MakeWindow(100, 100, 200, 200, 9);
  own.ownWindow = true;
  WindowCandidate app = MakeWindow(100, 100, 200, 200, 1);

  const Point inside{150, 150};
  EXPECT_EQ(-1, PickWindowCandidate({own}, inside));
  // 自有窗口虽然 Z 序最高，命中要落到它下面的第三方窗口
  EXPECT_EQ(1, PickWindowCandidate({own, app}, inside));
}

// 无激活层 / 透明穿透层（各类遮罩、HUD、拖影）不参与命中
TEST(window_candidates_excludes_overlay_layers) {
  WindowCandidate noActivate = MakeWindow(100, 100, 200, 200, 5);
  noActivate.noActivate = true;
  WindowCandidate clickThrough = MakeWindow(100, 100, 200, 200, 4);
  clickThrough.clickThrough = true;

  const Point inside{150, 150};
  EXPECT_EQ(-1, PickWindowCandidate({noActivate}, inside));
  EXPECT_EQ(-1, PickWindowCandidate({clickThrough}, inside));
}

// 零面积 / 负面积窗口不命中
TEST(window_candidates_excludes_zero_area) {
  const Point inside{100, 100};
  EXPECT_EQ(-1, PickWindowCandidate({MakeWindow(100, 100, 0, 200, 1)}, inside));
  EXPECT_EQ(-1, PickWindowCandidate({MakeWindow(100, 100, 200, 0, 1)}, inside));
  EXPECT_EQ(-1, PickWindowCandidate({MakeWindow(100, 100, -50, -50, 1)}, inside));
}

// 多窗口重叠：取 Z 序最大的（与数组顺序无关）
TEST(window_candidates_picks_topmost_by_z_order) {
  const std::vector<WindowCandidate> windows = {
      MakeWindow(100, 100, 200, 200, 1),
      MakeWindow(100, 100, 200, 200, 7),  // 最上层，但不在数组首位
      MakeWindow(100, 100, 200, 200, 3),
  };
  EXPECT_EQ(1, PickWindowCandidate(windows, Point{150, 150}));
  // 只在低两层内命中的点仍取低两层里更高的那个
  const std::vector<WindowCandidate> partial = {
      MakeWindow(100, 100, 400, 400, 1),
      MakeWindow(100, 100, 100, 100, 9),  // 上层但没盖住该点
      MakeWindow(100, 100, 400, 400, 5),
  };
  EXPECT_EQ(2, PickWindowCandidate(partial, Point{300, 300}));
  EXPECT_EQ(1, PickWindowCandidate(partial, Point{120, 120}));
}

// Z 序并列时保持数组靠前者（枚举顺序即 Z 序，仅供兜底）
TEST(window_candidates_z_order_tie_keeps_first) {
  const std::vector<WindowCandidate> windows = {
      MakeWindow(100, 100, 200, 200, 4),
      MakeWindow(100, 100, 200, 200, 4),
  };
  EXPECT_EQ(0, PickWindowCandidate(windows, Point{150, 150}));
}

// 工具窗（WS_EX_TOOLWINDOW：任务栏、浮动工具条）默认忽略，但它是唯一候选时兜底命中
TEST(window_candidates_tool_window_only_as_last_resort) {
  WindowCandidate tool = MakeWindow(100, 100, 200, 200, 6);
  tool.toolWindow = true;
  WindowCandidate app = MakeWindow(100, 100, 200, 200, 1);

  const Point inside{150, 150};
  EXPECT_EQ(0, PickWindowCandidate({tool}, inside));       // 唯一候选 → 命中
  EXPECT_EQ(1, PickWindowCandidate({tool, app}, inside));  // 有普通窗口 → 让位
  // 两个工具窗同时命中时无法判定，视为未命中
  WindowCandidate tool2 = MakeWindow(100, 100, 200, 200, 2);
  tool2.toolWindow = true;
  EXPECT_EQ(-1, PickWindowCandidate({tool, tool2}, inside));
}

// 置顶层永远高于普通层：遮罩（全屏置顶窗）出现时系统会把任务栏降到普通窗口之下，
// 但用户看到的仍是置顶的任务栏，因此按层级判定，而不是裸 Z 序
TEST(window_candidates_topmost_band_beats_normal_window) {
  WindowCandidate taskbar = MakeWindow(0, 1040, 1920, 40, 5);  // 枚举顺序被系统压低
  taskbar.toolWindow = true;
  taskbar.taskbar = true;
  taskbar.topmost = true;
  // 矩形一直延伸到屏幕外的普通窗口：几何上盖住任务栏，但层级在任务栏之下
  const WindowCandidate stretched = MakeWindow(1000, 60, 920, 1080, 9);

  EXPECT_EQ(0, PickWindowCandidate({taskbar, stretched}, Point{1500, 1060}));
  // 任务栏区域之外仍命中普通窗口
  EXPECT_EQ(1, PickWindowCandidate({taskbar, stretched}, Point{1500, 500}));
  // 真正置顶且盖住任务栏的窗口优先（用户明确接受"窗口盖住任务栏则选窗口"）
  WindowCandidate topApp = MakeWindow(0, 1040, 1920, 40, 9);
  topApp.topmost = true;
  EXPECT_EQ(1, PickWindowCandidate({taskbar, topApp}, Point{1500, 1060}));
}

// 任务栏虽然也带 WS_EX_TOOLWINDOW，但它是明确的可选目标：悬停任务栏只选任务栏，
// 不能被覆盖整屏的桌面层抢走（否则退化成"选中整个桌面"）
TEST(window_candidates_taskbar_wins_over_desktop_layer) {
  const Rect screen{0, 0, 1920, 1080};
  WindowCandidate taskbar = MakeWindow(0, 1040, 1920, 40, 9);
  taskbar.toolWindow = true;
  taskbar.taskbar = true;

  EXPECT_EQ(0, PickWindowCandidate({taskbar, MakeDesktopWindow(screen, 0)}, Point{500, 1060}));
  // 任务栏区域之外的桌面点仍然落回桌面层
  EXPECT_EQ(1, PickWindowCandidate({taskbar, MakeDesktopWindow(screen, 0)}, Point{500, 500}));
  // 任务栏上方有更上层的普通窗口时，普通窗口优先（Z 序高者胜）
  EXPECT_EQ(1, PickWindowCandidate({taskbar, MakeWindow(400, 300, 300, 300, 20), MakeDesktopWindow(screen, 0)},
                                   Point{500, 450}));
}

// 覆盖整屏的桌面窗口永远排在最下层：有更上层窗口时命中更上层的
TEST(window_candidates_desktop_only_hits_below_others) {
  const Rect screen{0, 0, 1920, 1080};
  const WindowCandidate desktop = MakeDesktopWindow(screen, 0);
  const WindowCandidate app = MakeWindow(300, 200, 400, 300, 2);

  // 空白处（只有桌面）→ 桌面命中
  EXPECT_EQ(0, PickWindowCandidate({desktop}, Point{50, 50}));
  EXPECT_EQ(0, PickWindowCandidate({desktop, app}, Point{50, 50}));
  // 桌面覆盖全屏，但窗口区域要命中窗口（app 在上层）
  EXPECT_EQ(0, PickWindowCandidate({app, desktop}, Point{400, 300}));
  EXPECT_EQ(1, PickWindowCandidate({desktop, app}, Point{400, 300}));
  // 桌面之上的透明/隐身层被排除后仍然落回桌面
  WindowCandidate cloakedOnTop = MakeDesktopWindow(screen, 7);
  cloakedOnTop.cloaked = true;
  EXPECT_EQ(1, PickWindowCandidate({cloakedOnTop, desktop, app}, Point{50, 50}));
}
