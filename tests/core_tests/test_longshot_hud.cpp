// 长截图 HUD（T2.4c）：引导卡与状态提示的分层窗几何
#include "TestRunner.h"

#include <windows.h>

#include "capture/MonitorManager.h"
#include "ui/D2DRenderer.h"
#include "ui/LongShotHud.h"

TEST(guide_card_centers_on_capture_area) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  xcap::GuideCard card;
  ASSERT_TRUE(card.Create(::GetModuleHandleW(nullptr), &renderer));
  EXPECT_FALSE(card.IsVisible());

  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  const xcap::Rect area{monitor.physicalWork.x + 200, monitor.physicalWork.y + 100, 1200, 800};
  card.Show(monitor, area);
  EXPECT_TRUE(card.IsVisible());
  const xcap::Rect rect = card.physicalRect();
  EXPECT_TRUE(rect.w > 0 && rect.h > 0);
  // 在采集区矩形内（居中，允许夹紧误差）
  EXPECT_TRUE(rect.x >= area.x && rect.x + rect.w <= area.x + area.w);
  EXPECT_TRUE(rect.y >= area.y && rect.y + rect.h <= area.y + area.h);
  // 文案逐字对齐原型
  EXPECT_TRUE(std::wstring(xcap::GuideCard::Title()) == L"滚动鼠标滚轮，向下拼接长图");
  EXPECT_TRUE(std::wstring(xcap::GuideCard::Subtitle()) == L"内容会实时追加到预览，无需按住任何按键");
  card.Hide();
  EXPECT_FALSE(card.IsVisible());
}

TEST(state_pill_shows_text_and_kind) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  xcap::StatePill pill;
  ASSERT_TRUE(pill.Create(::GetModuleHandleW(nullptr), &renderer));
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  const xcap::Rect area{monitor.physicalWork.x + 300, monitor.physicalWork.y + 100, 1000, 600};
  pill.Show(monitor, area, L"已到内容末尾，可直接保存或复制", xcap::PillKind::Info);
  EXPECT_TRUE(pill.IsVisible());
  EXPECT_TRUE(pill.text() == L"已到内容末尾，可直接保存或复制");
  EXPECT_TRUE(pill.kind() == xcap::PillKind::Info);
  // 位于采集区顶部附近，且在屏幕内
  const xcap::Rect rect = pill.physicalRect();
  EXPECT_TRUE(rect.y >= area.y);
  EXPECT_TRUE(rect.y + rect.h <= area.y + area.h);
  EXPECT_TRUE(rect.x >= monitor.physicalWork.x);
  EXPECT_TRUE(rect.x + rect.w <= monitor.physicalWork.x + monitor.physicalWork.w);

  pill.Show(monitor, area, L"图片较大，继续拼接可能变慢", xcap::PillKind::Warn);
  EXPECT_TRUE(pill.kind() == xcap::PillKind::Warn);
  // 空文案等于隐藏
  pill.Show(monitor, area, L"", xcap::PillKind::Info);
  EXPECT_FALSE(pill.IsVisible());
}
