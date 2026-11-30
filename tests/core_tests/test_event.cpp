#include "TestRunner.h"
#include "event.h"

using xcap::KeyCode;
using xcap::KeyEvent;
using xcap::Modifier;
using xcap::MouseEvent;
using xcap::MouseButton;
using xcap::WheelEvent;

TEST(modifier_combo_detection) {
  const Modifier ctrlShift = Modifier::Control | Modifier::Shift;
  EXPECT_TRUE(HasModifier(ctrlShift, Modifier::Control));
  EXPECT_TRUE(HasModifier(ctrlShift, Modifier::Shift));
  EXPECT_FALSE(HasModifier(ctrlShift, Modifier::Alt));

  // 无修饰键
  EXPECT_FALSE(HasModifier(Modifier::None, Modifier::Control));
}

TEST(key_event_reports_modifiers_and_key) {
  KeyEvent event;
  event.key = KeyCode::S;
  event.modifiers = Modifier::Control;
  event.isKeyDown = true;

  EXPECT_TRUE(event.HasModifier(Modifier::Control));
  EXPECT_FALSE(event.HasModifier(Modifier::Shift));
  EXPECT_TRUE(event.Is(KeyCode::S));
  EXPECT_FALSE(event.Is(KeyCode::Enter));
  EXPECT_TRUE(event.isKeyDown);
}

TEST(key_event_helpers_for_decision_keys) {
  // Enter 确认、Esc 退出是决策态的核心键位，提供语义化判断
  EXPECT_TRUE(xcap::MakeKeyDown(KeyCode::Enter).Is(KeyCode::Enter));
  EXPECT_TRUE(xcap::MakeKeyDown(KeyCode::Escape).Is(KeyCode::Escape));
  EXPECT_TRUE(xcap::MakeKeyDown(KeyCode::S, Modifier::Control)
                  .HasModifier(Modifier::Control));
}

TEST(wheel_delta_merging) {
  // 快速连续滚动产生的多个小 delta 需要合并成一次处理
  WheelEvent wheel;
  wheel.delta = 0;
  EXPECT_TRUE(wheel.IsEmpty());

  AccumulateWheel(wheel, 120);
  AccumulateWheel(wheel, 120);
  EXPECT_EQ(240, wheel.delta);
  EXPECT_FALSE(wheel.IsEmpty());

  wheel.Reset();
  EXPECT_EQ(0, wheel.delta);
}

TEST(mouse_event_types) {
  MouseEvent event;
  event.button = MouseButton::Left;
  event.isDown = true;
  event.position = xcap::Point{100, 200};

  EXPECT_TRUE(event.IsLeftDown());
  event.isDown = false;
  EXPECT_TRUE(event.IsLeftUp());

  event.button = MouseButton::Right;
  EXPECT_FALSE(event.IsLeftDown());
}

TEST(event_kind_enum_completeness) {
  // 事件类型必须覆盖：按键、鼠标、滚轮
  EXPECT_NE(xcap::EventKind::Unknown, xcap::EventKind::Key);
  EXPECT_NE(xcap::EventKind::Unknown, xcap::EventKind::Mouse);
  EXPECT_NE(xcap::EventKind::Unknown, xcap::EventKind::Wheel);
}
