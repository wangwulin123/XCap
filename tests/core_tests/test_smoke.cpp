#include "TestRunner.h"

// 冒烟用例：证明测试框架本身可用（注册、断言、计数、退出码）。
TEST(smoke_arithmetic) {
  EXPECT_EQ(2, 1 + 1);
  EXPECT_TRUE(true);
  EXPECT_FALSE(false);
  EXPECT_NEAR(0.54, 0.540001, 0.0001);
}
