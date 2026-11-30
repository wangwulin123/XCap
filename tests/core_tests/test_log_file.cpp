#include "TestRunner.h"
#include "LogFile.h"

#include <string>

using xcap::DateTime;

TEST(log_file_name_contains_date_time_and_pid) {
  const DateTime now{2026, 11, 30, 14, 22, 8};
  EXPECT_EQ(std::string("xcap-20261130-142208-p15872.log"),
            xcap::MakeLogFileName(now, 15872));
}

TEST(log_file_name_pads_single_digits) {
  const DateTime now{2026, 3, 7, 9, 5, 4};
  EXPECT_EQ(std::string("xcap-20260307-090504-p7.log"), xcap::MakeLogFileName(now, 7));
}

TEST(log_file_name_differs_per_launch) {
  const DateTime now{2026, 11, 30, 14, 22, 8};
  // 同一秒内两次启动靠进程号区分；不同秒靠时间区分
  EXPECT_TRUE(xcap::MakeLogFileName(now, 100) != xcap::MakeLogFileName(now, 101));
  DateTime later = now;
  later.second = 9;
  EXPECT_TRUE(xcap::MakeLogFileName(now, 100) != xcap::MakeLogFileName(later, 100));
  // 文件名里不含路径分隔符，可直接拼到目录后面
  const std::string name = xcap::MakeLogFileName(now, 100);
  EXPECT_TRUE(name.find('\\') == std::string::npos && name.find('/') == std::string::npos);
}
