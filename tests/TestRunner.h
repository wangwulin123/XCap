// XCap 极简单元测试框架（实施计划 D9：不引入 GoogleTest，保持 TEST(name) 风格）
//
// 用法：
//   #include "TestRunner.h"
//   TEST(geometry_from_points) {
//     EXPECT_EQ(Rect::FromPoints({10, 10}, {0, 0}).w, 10);
//   }
//
// 运行：xcap_core_tests [--filter=子串] [--list]
//   --filter 按测试名子串过滤；--list 只列名字不执行。
//
// 约定：
//   EXPECT_* 失败后继续执行当前用例；ASSERT_* 失败后立即终止当前用例（仍继续跑其它用例）。
//   退出码 ＝ 失败用例数 > 0 ? 1 : 0。

#pragma once

#include <cstdio>
#include <cstring>
#include <exception>
#include <ostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace xcaptest {

struct TestCase {
  const char* name;
  void (*fn)();
};

inline std::vector<TestCase>& Registry() {
  static std::vector<TestCase> registry;
  return registry;
}

struct Registrar {
  Registrar(const char* name, void (*fn)()) { Registry().push_back(TestCase{name, fn}); }
};

// 断言失败：记录在案，EXPECT 继续跑当前用例
struct FailureInfo {
  std::string test;
  std::string location;
  std::string message;
};

struct AssertionFailed {
  FailureInfo info;
};

inline std::vector<FailureInfo>& Failures() {
  static std::vector<FailureInfo> failures;
  return failures;
}

inline const char*& CurrentTest() {
  static const char* current = "";
  return current;
}

template <class T>
std::string ToString(const T& value) {
  if constexpr (requires(std::ostream& os, const T& v) { os << v; }) {
    std::ostringstream oss;
    oss << value;
    return oss.str();
  } else {
    return "<不可打印>";
  }
}

inline std::string ToString(bool value) { return value ? "true" : "false"; }

inline std::string ToString(const std::wstring& value) {
  std::string out;
  out.reserve(value.size());
  for (wchar_t ch : value) {
    out.push_back(ch < 128 ? static_cast<char>(ch) : '?');
  }
  return out;
}

inline void ReportFailure(const char* file, int line, const std::string& message, bool fatal) {
  FailureInfo info;
  info.test = CurrentTest();
  info.location = std::string(file) + ":" + std::to_string(line);
  info.message = message;
  Failures().push_back(info);
  if (fatal) {
    throw AssertionFailed{info};
  }
}

struct TestResult {
  int passed = 0;
  int failed = 0;
  int skipped = 0;
};

inline bool MatchesFilter(const char* name, const std::string& filter) {
  return filter.empty() || std::strstr(name, filter.c_str()) != nullptr;
}

inline int Run(const std::string& filter, bool listOnly) {
  TestResult result;
  for (const TestCase& test : Registry()) {
    if (!MatchesFilter(test.name, filter)) {
      ++result.skipped;
      continue;
    }
    if (listOnly) {
      std::printf("%s\n", test.name);
      continue;
    }

    CurrentTest() = test.name;
    const size_t failureMark = Failures().size();
    try {
      test.fn();
    } catch (const AssertionFailed&) {
      // 已记录，不必重复
    } catch (const std::exception& ex) {
      ReportFailure(test.name, 0, std::string("未预期异常：") + ex.what(), false);
    } catch (...) {
      ReportFailure(test.name, 0, "未预期未知异常", false);
    }

    if (Failures().size() == failureMark) {
      ++result.passed;
    } else {
      ++result.failed;
    }
  }

  if (listOnly) {
    return 0;
  }

  for (const FailureInfo& failure : Failures()) {
    std::printf("[失败] %s  (%s)\n    %s\n", failure.test.c_str(), failure.location.c_str(),
                failure.message.c_str());
  }
  std::printf("通过 %d / 失败 %d / 跳过 %d（共 %d）\n", result.passed, result.failed, result.skipped,
              result.passed + result.failed + result.skipped);
  return result.failed == 0 ? 0 : 1;
}

inline int Main(int argc, char** argv) {
  std::string filter;
  bool listOnly = false;
  for (int i = 1; i < argc; ++i) {
    const char* arg = argv[i];
    if (std::strncmp(arg, "--filter=", 9) == 0) {
      filter = arg + 9;
    } else if (std::strcmp(arg, "--list") == 0) {
      listOnly = true;
    } else if (arg[0] != '-') {
      filter = arg;
    }
  }
  return Run(filter, listOnly);
}

}  // namespace xcaptest

#define XCAP_TEST_CONCAT_INNER(a, b) a##b
#define XCAP_TEST_CONCAT(a, b) XCAP_TEST_CONCAT_INNER(a, b)

#define TEST(name)                                                                       \
  static void XCAP_TEST_CONCAT(xcap_test_body_, name)();                                 \
  static ::xcaptest::Registrar XCAP_TEST_CONCAT(xcap_test_reg_, name)(                   \
      #name, &XCAP_TEST_CONCAT(xcap_test_body_, name));                                  \
  static void XCAP_TEST_CONCAT(xcap_test_body_, name)()

#define EXPECT_TRUE(expr)                                                            \
  do {                                                                               \
    if (!(expr)) {                                                                   \
      ::xcaptest::ReportFailure(__FILE__, __LINE__,                                  \
                                "EXPECT_TRUE(" #expr ") 实际为 false", false);        \
    }                                                                                \
  } while (0)

#define EXPECT_FALSE(expr)                                                           \
  do {                                                                               \
    if ((expr)) {                                                                    \
      ::xcaptest::ReportFailure(__FILE__, __LINE__,                                  \
                                "EXPECT_FALSE(" #expr ") 实际为 true", false);        \
    }                                                                                \
  } while (0)

#define EXPECT_EQ(expected, actual)                                                       \
  do {                                                                                    \
    const auto& xcap_expected_value = (expected);                                          \
    const auto& xcap_actual_value = (actual);                                              \
    if (!(xcap_expected_value == xcap_actual_value)) {                                     \
      ::xcaptest::ReportFailure(__FILE__, __LINE__,                                        \
                                std::string("EXPECT_EQ(" #expected ", " #actual ") 期望 ") + \
                                    ::xcaptest::ToString(xcap_expected_value) + " 实际 " +   \
                                    ::xcaptest::ToString(xcap_actual_value),                 \
                                false);                                                      \
    }                                                                                        \
  } while (0)

#define EXPECT_NE(unexpected, actual)                                                     \
  do {                                                                                    \
    const auto& xcap_unexpected_value = (unexpected);                                      \
    const auto& xcap_actual_value = (actual);                                              \
    if (xcap_unexpected_value == xcap_actual_value) {                                       \
      ::xcaptest::ReportFailure(__FILE__, __LINE__,                                          \
                                std::string("EXPECT_NE(" #unexpected ", " #actual ") 都等于 ") + \
                                    ::xcaptest::ToString(xcap_actual_value),                     \
                                false);                                                          \
    }                                                                                        \
  } while (0)

#define EXPECT_NEAR(expected, actual, tolerance)                                          \
  do {                                                                                    \
    const double xcap_expected_value = (expected);                                         \
    const double xcap_actual_value = (actual);                                             \
    const double xcap_diff = xcap_expected_value - xcap_actual_value;                       \
    if (!(xcap_diff <= (tolerance) && -xcap_diff <= (tolerance))) {                          \
      ::xcaptest::ReportFailure(__FILE__, __LINE__,                                          \
                                std::string("EXPECT_NEAR(" #actual ") 期望 ") +               \
                                    ::xcaptest::ToString(xcap_expected_value) + " 实际 " +    \
                                    ::xcaptest::ToString(xcap_actual_value),                  \
                                false);                                                        \
    }                                                                                        \
  } while (0)

#define ASSERT_TRUE(expr)                                                                \
  do {                                                                                   \
    if (!(expr)) {                                                                       \
      ::xcaptest::ReportFailure(__FILE__, __LINE__,                                      \
                                "ASSERT_TRUE(" #expr ") 实际为 false", true);            \
    }                                                                                    \
  } while (0)

#define ASSERT_EQ(expected, actual)                                                        \
  do {                                                                                     \
    const auto& xcap_expected_value = (expected);                                           \
    const auto& xcap_actual_value = (actual);                                               \
    if (!(xcap_expected_value == xcap_actual_value)) {                                      \
      ::xcaptest::ReportFailure(__FILE__, __LINE__,                                         \
                                std::string("ASSERT_EQ(" #expected ", " #actual ") 期望 ") +  \
                                    ::xcaptest::ToString(xcap_expected_value) + " 实际 " +    \
                                    ::xcaptest::ToString(xcap_actual_value),                  \
                                true);                                                        \
    }                                                                                        \
  } while (0)
