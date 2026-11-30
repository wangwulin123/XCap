#include "TestRunner.h"
#include "app/SingleInstance.h"

TEST(single_instance_first_acquire_wins) {
  xcap::SingleInstance first;
  EXPECT_TRUE(first.Acquire());
  EXPECT_TRUE(first.IsPrimary());
  first.Release();
}

TEST(single_instance_second_acquire_loses) {
  xcap::SingleInstance first;
  ASSERT_TRUE(first.Acquire());

  xcap::SingleInstance second;
  EXPECT_FALSE(second.Acquire());
  EXPECT_FALSE(second.IsPrimary());
  second.Release();

  first.Release();

  // 首个实例释放后，新实例应能拿到所有权
  xcap::SingleInstance third;
  EXPECT_TRUE(third.Acquire());
  third.Release();
}

TEST(single_instance_wake_event_created) {
  xcap::SingleInstance first;
  ASSERT_TRUE(first.Acquire());
  EXPECT_TRUE(first.WakeEvent() != nullptr);

  // 第二个实例可以通过同一命名事件通知首个实例
  xcap::SingleInstance second;
  EXPECT_FALSE(second.Acquire());
  second.SignalPrimary();
  EXPECT_TRUE(::WaitForSingleObject(first.WakeEvent(), 1000) == WAIT_OBJECT_0);

  first.ResetWakeEvent();
  EXPECT_TRUE(::WaitForSingleObject(first.WakeEvent(), 0) == WAIT_TIMEOUT);

  first.Release();
}

TEST(single_instance_destructor_releases) {
  {
    xcap::SingleInstance scoped;
    EXPECT_TRUE(scoped.Acquire());
  }
  xcap::SingleInstance next;
  EXPECT_TRUE(next.Acquire());
  next.Release();
}
